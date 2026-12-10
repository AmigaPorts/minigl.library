/* The Hyperion MiniGL Open Source License applies to this frontend. */
#include "context.h"
#include <mgl/clip.h>
#include <libraries/Picasso96.h>
#include <stdint.h>
#include <string.h>

int g_mglv3d_vb_gather;
int g_mglv3d_direct;
int g_mglv3d_direct_base;

/* The frontend's direct array optimization requires GPU-readable vertex
 * addresses. The NVIDIA interface consumes gathered homogeneous vertices. */
int mglv3d_direct_shape(GLcontext gl)
{
    (void)gl;
    return 0;
}

void releaseRenderStorage(struct NvidiaContext* nv)
{
    submitPendingTriangles(nv);
    if (nv->tile_alloc) {
        freeDrawableMemory(nv->drawable, nv->tile_alloc);
        nv->tile_alloc = NULL;
    }
    nv->tile_valid = nv->tile_dirty = FALSE;
    nv->render = (struct G84RenderState){0};
}

static BOOL prepareRender(struct NvidiaContext* nv)
{
    const struct G84DrawTarget* target = windowDrawTarget(nv->drawable);
    GLcontext gl = &nv->gl;
    if (!nv->tile_alloc) {
        unsigned color_bytes = target->surface->RGBFormat == RGBFB_R5G6B5PC ? 2 : 4;
        /* Tesla uses four rows per GOB, Maxwell uses eight. Padding to an
         * integral number of either prevents sharing the tail with depth. */
        ULONG rows = ((ULONG)target->height + 7) & ~7UL;
        ULONG color_pitch = ((ULONG)target->width * color_bytes + 63) & ~63UL;
        ULONG depth_pitch = ((ULONG)target->width * (gl->backend.zbuffer_bits / 8) + 63) & ~63UL;
        uint64_t color = ((uint64_t)color_pitch * rows + 4095) & ~UINT64_C(4095);
        uint64_t depth = ((uint64_t)depth_pitch * rows + 4095) & ~UINT64_C(4095);
        if (color + depth + 4095 > 0x7fffffffUL) {
            return FALSE;
        }
        nv->tile_alloc = allocDrawableMemory(nv->drawable, color + depth + 4095);
        if (!nv->tile_alloc) {
            return FALSE;
        }
        nv->render.color = (APTR)(((ULONG)nv->tile_alloc + 4095) & ~4095UL);
        nv->render.depth = depth ? (UBYTE*)nv->render.color + (ULONG)color : NULL;
        nv->render.depth_bits = gl->backend.zbuffer_bits;
    }
    nv->render.target = *target;
    if (!nv->tile_valid) {
        const struct G84RenderCommand cmd = { .state = &nv->render, .operation = NVIDIA_RENDER_LOAD };
        if (!runDrawableCommand(nv->drawable, &cmd)) {
            return FALSE;
        }
        nv->tile_valid = TRUE;
    }

    struct G84RenderState* state = &nv->render;
    state->depth_func = gl->DepthTest_State ? GL_NEVER + gl->backend.zmode : 0;
    state->depth_write = gl->DepthTest_State && gl->DepthMask;
    state->alpha_func = gl->AlphaTest_State ? GL_NEVER + gl->backend.alpha_func : 0;
    state->alpha_ref = gl->backend.alpha_ref;
    state->blend = !!gl->Blend_State;
    state->src_rgb = gl->CurBlendSrc;
    state->dst_rgb = gl->CurBlendDst;
    state->src_alpha = gl->SrcAlpha;
    state->dst_alpha = gl->DstAlpha;
    static const UWORD equation[] = { 0x8006, 0x800a, 0x800b, 0x8007, 0x8008 };
    if (state->blend && (gl->backend.blend_color_equation >= 5 || gl->backend.blend_alpha_equation >= 5)) {
        return FALSE;
    }
    state->equation_rgb = state->blend ? equation[gl->backend.blend_color_equation] : 0;
    state->equation_alpha = state->blend ? equation[gl->backend.blend_alpha_equation] : 0;
    state->color_mask = !!gl->ColorMaskR | (!!gl->ColorMaskG << 1) | (!!gl->ColorMaskB << 2) | (!!gl->ColorMaskA << 3);
    state->polygon_offset = !!gl->PolygonOffsetFill_State;
    state->offset_factor = gl->PolygonOffsetFactor;
    state->offset_units = 2.0f * gl->PolygonOffsetUnits;
    return TRUE;
}

BOOL resolveContext(struct NvidiaContext* nv)
{
    if (!submitPendingTriangles(nv)) {
        return FALSE;
    }
    if (!nv->tile_dirty) {
        return waitDrawableGpu(nv->drawable);
    }
    const struct G84RenderCommand cmd = { .state = &nv->render, .operation = NVIDIA_RENDER_STORE };
    if (!runDrawableCommand(nv->drawable, &cmd)) {
        return FALSE;
    }
    nv->tile_dirty = FALSE;
    return TRUE;
}

static BOOL runRenderWork(struct NvidiaContext* nv, const struct G84RenderCommand* cmd)
{
    // These contexts own the target and are already allowed to defer draws.
    if (nv->gl.inputWindow && nv->gl.RequestedBuffers >= 2 && !nv->linear_locked) {
        return queueDrawableCommand(nv->drawable, cmd);
    }
    return runDrawableCommand(nv->drawable, cmd);
}

BOOL submitPendingTriangles(struct NvidiaContext* nv)
{
    if (!nv->pending_count) {
        return TRUE;
    }

    struct G84RenderCommand cmd = {
        .operation = NVIDIA_RENDER_DRAW,
        .state = &nv->pending_state,
        .vertices = nv->pending_vertices,
        .coordinates = nv->pending_state.textures[0].rgba ? nv->pending_coordinates : NULL,
        .count = nv->pending_count
    };
    nv->pending_count = 0;
    if (!runRenderWork(nv, &cmd)) {
        GLFlagError(&nv->gl, 1, GL_INVALID_OPERATION);
        return FALSE;
    }

    nv->tile_dirty = TRUE;
    return TRUE;
}

static BOOL drawBatch(APTR opaque, const struct G84ClipVertex* vertices, UWORD count)
{
    struct NvidiaContext* nv = opaque;
    if (nv->pending_count && (count > NVIDIA_TRIANGLE_BATCH_MAX - nv->pending_count ||
        memcmp(&nv->pending_state, &nv->render, sizeof(nv->render)))) {
        if (!submitPendingTriangles(nv)) {
            return FALSE;
        }
    }

    if (!nv->pending_count) {
        nv->pending_state = nv->render;
    }

    if (nv->texture_units) {
        for (unsigned i = 0; i < count; ++i) {
            if (nv->source_unit[0] == 1) {
                nv->coordinates[i].s0 = nv->coordinates[i].s1;
                nv->coordinates[i].t0 = nv->coordinates[i].t1;
            }
            if (nv->replace_color) {
                nv->batch[i].rgba |= nv->replace_color == 7 ? 0x00ffffffUL : 0xffffffffUL;
            }
        }
    }
    memcpy(nv->pending_vertices + nv->pending_count, vertices, count * sizeof(*vertices));
    if (nv->texture_units) {
        memcpy(nv->pending_coordinates + nv->pending_count, nv->coordinates, count * sizeof(*nv->coordinates));
    }

    nv->pending_count += count;

    /* A double-buffered window presents its private render storage at swap.
     * Single buffers, locked storage and application bitmaps stay synchronous. */
    return (nv->gl.inputWindow && nv->gl.RequestedBuffers >= 2 && !nv->linear_locked) ||
        submitPendingTriangles(nv);
}

static void draw(GLcontext gl, GLenum mode, const int* indices, int count, BOOL clipped)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    struct G84DrawTarget* target = windowDrawTarget(nv->drawable);
    setDrawRegion(target, gl);
    if (!target->scissor_width || !target->scissor_height || gl->DrawBufferMode == GL_NONE) {
        return;
    }
    BOOL pipeline = hasDrawablePipeline(nv->drawable);
    if (gl->Lighting_State || gl->Fog_State || (pipeline ? (!prepareRender(nv) || !bindContextTextures(nv)) :
        (gl->Texture2D_State[0] || gl->Texture2D_State[1] || gl->DepthTest_State || gl->Blend_State ||
        gl->AlphaTest_State || !gl->ColorMaskR || !gl->ColorMaskG || !gl->ColorMaskB || !gl->ColorMaskA))) {
        GLFlagError(gl, 1, GL_INVALID_OPERATION);
        return;
    }
    if (!submitGeometry(gl, mode, indices, count, clipped, nv->batch, NVIDIA_TRIANGLE_BATCH_MAX,
        pipeline ? drawBatch : drawWindowTriangles, pipeline ? (APTR)nv : (APTR)nv->drawable,
        pipeline && nv->texture_units ? nv->coordinates : NULL)) {
        GLFlagError(gl, 1, GL_INVALID_OPERATION);
    } else {
        nv->dirty = TRUE;
    }
}

void d_DrawTriangles(GLcontext gl) { draw(gl, GL_TRIANGLES, NULL, gl->VertexBufferPointer, FALSE); }
void d_DrawTriangleStrip(GLcontext gl) { draw(gl, GL_TRIANGLE_STRIP, NULL, gl->VertexBufferPointer, FALSE); }
void d_DrawTriangleFan(GLcontext gl) { draw(gl, gl->CurrentPrimitive == GL_POLYGON ? GL_POLYGON : GL_TRIANGLE_FAN, NULL, gl->VertexBufferPointer, FALSE); }
void d_DrawQuads(GLcontext gl) { draw(gl, GL_QUADS, NULL, gl->VertexBufferPointer, FALSE); }
void d_DrawQuadStrip(GLcontext gl) { draw(gl, GL_QUAD_STRIP, NULL, gl->VertexBufferPointer, FALSE); }
void d_DrawPoints(GLcontext gl) { draw(gl, GL_POINTS, NULL, gl->VertexBufferPointer, FALSE); }
void d_DrawLines(GLcontext gl) { draw(gl, GL_LINES, NULL, gl->VertexBufferPointer, FALSE); }
void d_DrawLineStrip(GLcontext gl) { draw(gl, GL_LINE_STRIP, NULL, gl->VertexBufferPointer, FALSE); }
void d_DrawLineLoop(GLcontext gl) { draw(gl, GL_LINE_LOOP, NULL, gl->VertexBufferPointer, FALSE); }

void dh_DrawPoly(GLcontext gl, MGLPolygon* poly) { draw(gl, GL_POLYGON, poly->verts, poly->numverts, TRUE); }
void dh_DrawLine(GLcontext gl, MGLPolygon* poly) { draw(gl, GL_LINES, poly->verts, 2, TRUE); }

void d_DrawTrianglesLocked(GLcontext gl, int count, GLenum type, const GLvoid* elements, int first)
{
    int indices[96];
    if (type != GL_UNSIGNED_BYTE && type != GL_UNSIGNED_SHORT && type != GL_UNSIGNED_INT) {
        GLFlagError(gl, 1, GL_INVALID_ENUM);
        return;
    }
    for (int start = 0; start < count; start += 96) {
        int batch = count - start > 96 ? 96 : count - start;
        for (int i = 0; i < batch; ++i) {
            unsigned index = type == GL_UNSIGNED_INT ? ((const GLuint*)elements)[start + i] :
                (type == GL_UNSIGNED_SHORT ? ((const GLushort*)elements)[start + i] : ((const GLubyte*)elements)[start + i]);
            if (index < (unsigned)first || index - first >= gl->VertexBufferPointer) {
                GLFlagError(gl, 1, GL_INVALID_VALUE);
                return;
            }
            indices[i] = index - first;
        }
        draw(gl, GL_TRIANGLES, indices, batch, FALSE);
    }
}

void GLClear(GLcontext gl, GLbitfield mask)
{
    if (gl->CurrentPrimitive != GL_BASE || (mask & ~(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | 0x400 | 0x200))) {
        GLFlagError(gl, 1, gl->CurrentPrimitive == GL_BASE ? GL_INVALID_VALUE : GL_INVALID_OPERATION);
        return;
    }
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (hasDrawablePipeline(nv->drawable)) {
        setClearRegion(windowDrawTarget(nv->drawable), gl);
        ULONG color = gl->ClearColor;
        if (!prepareRender(nv)) {
            GLFlagError(gl, 1, GL_OUT_OF_MEMORY);
            return;
        }
        const struct G84RenderCommand cmd = { .state = &nv->render, .operation = NVIDIA_RENDER_CLEAR,
            .clear_channels = (mask & GL_COLOR_BUFFER_BIT) && gl->DrawBufferMode != GL_NONE ? nv->render.color_mask : 0,
            .clear_depth = (mask & GL_DEPTH_BUFFER_BIT) && gl->DepthMask,
            .depth_value = gl->ClearDepth,
            .color_value = { ((color >> 16) & 255) / 255.f, ((color >> 8) & 255) / 255.f,
                (color & 255) / 255.f, (color >> 24) / 255.f } };
        if (cmd.clear_depth || cmd.clear_channels) {
            if (!submitPendingTriangles(nv) || !runRenderWork(nv, &cmd)) {
                GLFlagError(gl, 1, GL_INVALID_OPERATION);
                return;
            }
            if (cmd.clear_channels) {
                nv->tile_dirty = nv->dirty = TRUE;
            }
        }
        return;
    }
    if (mask & GL_COLOR_BUFFER_BIT && gl->DrawBufferMode != GL_NONE) {
        struct NvidiaContext* nv = (struct NvidiaContext*)gl;
        setClearRegion(windowDrawTarget(nv->drawable), gl);
        ULONG color = gl->ClearColor;
        clearWindowDrawable(nv->drawable, color >> 16, color >> 8, color, color >> 24);
        nv->dirty = TRUE;
    }
}

void MGLFlushPendingRender(GLcontext gl)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (!submitPendingTriangles(nv)) {
        return;
    }
    if (!waitDrawableGpu(nv->drawable)) {
        GLFlagError(gl, 1, GL_INVALID_OPERATION);
        return;
    }
    if (nv->linear_locked && !resolveContext(nv)) {
        GLFlagError(gl, 1, GL_INVALID_OPERATION);
        return;
    }
    if (nv->dirty && gl->DrawBufferMode == GL_FRONT && gl->RequestedBuffers < 2) {
        if (resolveContext(nv) && presentWindowDrawable(nv->drawable)) {
            nv->dirty = FALSE;
        }
    }
}
