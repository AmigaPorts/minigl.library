/* The Hyperion MiniGL Open Source License applies to this frontend. */

#include "geometry.h"

extern void m_BuildInverted(GLcontext context);
extern void m_CombineMatrices(GLcontext context);

struct TriangleBatch {
    GLcontext context;
    const int* indices;
    BOOL clip_space;
    struct G84ClipVertex* vertices;
    struct G84TextureCoordinates* coords;
    UWORD count;
    UWORD capacity;
    SubmitTriangles submit;
    APTR data;
};

static UWORD clipEdge(long long edge, UWORD limit)
{
    if (edge <= 0) {
        return 0;
    }
    return edge < limit ? (UWORD)edge : limit;
}

void setClearRegion(struct G84DrawTarget* target, GLcontext context)
{
    UWORD left = 0, right = target->width, bottom = 0, top = target->height;
    if (context->Scissor_State) {
        /* OpenGL permits origins outside the drawable, including negative ones.
         * Clip both endpoints before converting to the card's unsigned fields. */
        const GLint* box = context->ScissorBox;
        left = clipEdge(box[0], target->width);
        right = clipEdge((long long)box[0] + box[2], target->width);
        bottom = clipEdge(box[1], target->height);
        top = clipEdge((long long)box[1] + box[3], target->height);
    }

    target->scissor_x = left;
    target->scissor_y = target->height - top;
    target->scissor_width = right - left;
    target->scissor_height = top - bottom;
}

static void clipInterval(UWORD* origin, UWORD* size, UWORD first, UWORD end)
{
    UWORD last = *origin + *size;
    if (*origin < first) {
        *origin = first;
    }
    if (last > end) {
        last = end;
    }
    *size = last > *origin ? last - *origin : 0;
}

void setDrawRegion(struct G84DrawTarget* target, GLcontext context)
{
    setClearRegion(target, context);

    const GLint* viewport = context->ViewportBox;
    target->scale[0] = viewport[2] * 0.5f;
    target->scale[1] = viewport[3] * -0.5f;
    target->scale[2] = context->sz;
    target->translate[0] = viewport[0] + target->scale[0];
    target->translate[1] = (FLOAT)target->height - (FLOAT)viewport[1] + target->scale[1];
    target->translate[2] = context->az;

    /* NV50 permits guard-band triangles outside the viewport transform.
     * Restrict rasterization to its bounds. Clears use the scissor alone. */
    UWORD left = clipEdge(viewport[0], target->width);
    UWORD right = clipEdge((long long)viewport[0] + viewport[2], target->width);
    UWORD bottom = clipEdge(viewport[1], target->height);
    UWORD top = clipEdge((long long)viewport[1] + viewport[3], target->height);
    clipInterval(&target->scissor_x, &target->scissor_width, left, right);
    clipInterval(&target->scissor_y, &target->scissor_height, target->height - top, target->height - bottom);
}

static ULONG channel(GLfloat value)
{
    if (!(value > 0.0f)) {
        return 0;
    }
    if (value >= 1.0f) {
        return 255;
    }

    return (ULONG)(value * 255.0f + 0.5f);
}

static ULONG packColor(const MGLColor* color)
{
    return channel(color->r) | channel(color->g) << 8 | channel(color->b) << 16 | channel(color->a) << 24;
}

static const MGLVertex* getVertex(const struct TriangleBatch* batch, int index)
{
    return &batch->context->VertexBuffer[batch->indices ? batch->indices[index] : index];
}

/* MiniGL also accepts the standard GL token from clients using desktop headers. */
static BOOL sphereMap(GLenum mode)
{
    return mode == GL_SPHERE_MAP || mode == 0x2402;
}

static GLfloat planeCoordinate(const GLfloat* plane, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    return plane[0] * x + plane[1] * y + plane[2] * z + plane[3] * w;
}

static struct G84TextureCoordinates textureCoordinates(GLcontext context, const MGLVertex* vertex)
{
    struct G84TextureCoordinates uv = {vertex->v.u0, vertex->v.v0, vertex->v.u1, vertex->v.v1};
    GLenum s = context->TextureGenS_State ? context->TexGenModeS : 0;
    GLenum t = context->TextureGenT_State ? context->TexGenModeT : 0;
    if (!s && !t) {
        return uv;
    }

    GLfloat x = vertex->v.x, y = vertex->v.y, z = vertex->v.z, w = vertex->v.w;
    if (s == GL_OBJECT_LINEAR) {
        uv.s0 = planeCoordinate(context->ObjectPlaneS, x, y, z, w);
    }
    if (t == GL_OBJECT_LINEAR) {
        uv.t0 = planeCoordinate(context->ObjectPlaneT, x, y, z, w);
    }

    BOOL reflectS = sphereMap(s);
    BOOL reflectT = sphereMap(t);
    if (!reflectS && !reflectT && s != GL_EYE_LINEAR && t != GL_EYE_LINEAR) {
        return uv;
    }

    const GLfloat* m = CurrentMV->v;
    GLfloat ex = m[OF_11] * x + m[OF_12] * y + m[OF_13] * z + m[OF_14] * w;
    GLfloat ey = m[OF_21] * x + m[OF_22] * y + m[OF_23] * z + m[OF_24] * w;
    GLfloat ez = m[OF_31] * x + m[OF_32] * y + m[OF_33] * z + m[OF_34] * w;
    if (s == GL_EYE_LINEAR || t == GL_EYE_LINEAR) {
        GLfloat ew = m[OF_41] * x + m[OF_42] * y + m[OF_43] * z + m[OF_44] * w;
        if (s == GL_EYE_LINEAR) {
            uv.s0 = planeCoordinate(context->EyePlaneS, ex, ey, ez, ew);
        }
        if (t == GL_EYE_LINEAR) {
            uv.t0 = planeCoordinate(context->EyePlaneT, ex, ey, ez, ew);
        }
    }

    if (!reflectS && !reflectT) {
        return uv;
    }

    /* Transform normals by the inverse transpose of the modelview rotation.
     * Keep the eye vector unnormalized until projection onto the sphere. */
    if (!context->InvRotValid) {
        m_BuildInverted(context);
    }
    const GLfloat* inv = context->InvRot;
    unsigned normal = vertex->normal;
    if (!context->NormalBuffer || normal >= context->VertexBufferSize) {
        return uv;
    }
    const MGLNormal* n = &context->NormalBuffer[normal];
    GLfloat nx = inv[0] * n->x + inv[3] * n->y + inv[6] * n->z;
    GLfloat ny = inv[1] * n->x + inv[4] * n->y + inv[7] * n->z;
    GLfloat nz = inv[2] * n->x + inv[5] * n->y + inv[8] * n->z;
    GLfloat twiceDot = 2.0f * (nx * ex + ny * ey + nz * ez);
    GLfloat rx = ex - nx * twiceDot;
    GLfloat ry = ey - ny * twiceDot;
    GLfloat rz = ez - nz * twiceDot + __builtin_sqrt(ex * ex + ey * ey + ez * ez);
    GLfloat length = __builtin_sqrt(rx * rx + ry * ry + rz * rz);
    GLfloat scale = length > 0.0f ? 0.5f / length : 0.0f;
    if (reflectS) {
        uv.s0 = 0.5f + rx * scale;
    }
    if (reflectT) {
        uv.t0 = 0.5f + ry * scale;
    }
    return uv;
}

static void transformVertex(const struct TriangleBatch* batch, struct G84ClipVertex* out, const MGLVertex* in)
{
    if (batch->clip_space) {
        out->x = in->bx;
        out->y = in->by;
        out->z = in->bz;
        out->w = in->bw;
        return;
    }

    const GLfloat* m = batch->context->CombinedMatrix.v;
    GLfloat x = in->v.x;
    GLfloat y = in->v.y;
    GLfloat z = in->v.z;
    GLfloat w = in->v.w;

    out->x = m[OF_11] * x + m[OF_12] * y + m[OF_13] * z + m[OF_14] * w;
    out->y = m[OF_21] * x + m[OF_22] * y + m[OF_23] * z + m[OF_24] * w;
    out->z = m[OF_31] * x + m[OF_32] * y + m[OF_33] * z + m[OF_34] * w;
    out->w = m[OF_41] * x + m[OF_42] * y + m[OF_43] * z + m[OF_44] * w;
}

/* Keep the diagonal and winding of the expanded geometry. Indices start at
 * the first vertex of this primitive, which can be odd in a shared batch. */
unsigned buildTriangleIndices(GLenum mode, unsigned first, unsigned count, UWORD* indices)
{
    UWORD* dst = indices;
    if (mode == GL_QUADS || mode == GL_QUAD_STRIP) {
        unsigned step = mode == GL_QUADS ? 4 : 2;
        for (unsigned i = first; i + 3 < first + count; i += step) {
            unsigned c = mode == GL_QUADS ? i + 2 : i + 3;
            unsigned d = mode == GL_QUADS ? i + 3 : i + 2;
            *dst++ = i;
            *dst++ = i + 1;
            *dst++ = c;
            *dst++ = i;
            *dst++ = c;
            *dst++ = d;
        }
    } else {
        for (unsigned i = first + 2; i < first + count; ++i) {
            if (mode == GL_TRIANGLE_STRIP) {
                unsigned odd = (i - first) & 1;
                *dst++ = i - 2 + odd;
                *dst++ = i - 1 - odd;
            } else {
                *dst++ = first;
                *dst++ = i - 1;
            }
            *dst++ = i;
        }
    }

    return dst - indices;
}

BOOL prepareSphereMap(GLcontext context, unsigned count)
{
    if (!context->TextureGenS_State || !context->TextureGenT_State ||
        !sphereMap(context->TexGenModeS) || !sphereMap(context->TexGenModeT) || !context->NormalBuffer) {
        return FALSE;
    }

    for (unsigned i = 0; i < count; ++i) {
        if (context->VertexBuffer[i].normal >= context->VertexBufferSize) {
            return FALSE;
        }
    }

    if (!context->CombinedValid) {
        m_CombineMatrices(context);
    }
    if (!context->InvRotValid) {
        m_BuildInverted(context);
    }

    return TRUE;
}

/* Sphere mapping generates both coordinates. Reuse the UV attribute for
 * the object-space normal without increasing the vertex upload size. */
void gatherSphereVertices(GLcontext context, unsigned count, struct G84ClipVertex* out,
    struct G84TextureCoordinates* normals)
{
    for (unsigned i = 0; i < count; ++i) {
        const MGLVertex* source = &context->VertexBuffer[i];
        const MGLNormal* n = &context->NormalBuffer[source->normal];

        out[i] = (struct G84ClipVertex){source->v.x, source->v.y, source->v.z, source->v.w,
            packColor(&source->color)};
        normals[i] = (struct G84TextureCoordinates){n->x, n->y, n->z, 0.0f};
    }
}

void transformVertices(GLcontext context, unsigned count, struct G84ClipVertex* out,
    struct G84TextureCoordinates* coords)
{
    if (!context->CombinedValid) {
        m_CombineMatrices(context);
    }

    struct TriangleBatch batch = {.context = context};
    for (unsigned i = 0; i < count; ++i) {
        const MGLVertex* source = &context->VertexBuffer[i];
        transformVertex(&batch, &out[i], source);
        out[i].rgba = packColor(&source->color);
        if (coords) {
            coords[i] = textureCoordinates(context, source);
        }
    }
}

static BOOL flushBatch(struct TriangleBatch* batch, unsigned needed)
{
    if (batch->capacity - batch->count < needed) {
        if (!batch->submit(batch->data, batch->vertices, batch->count)) {
            return FALSE;
        }
        batch->count = 0;
    }
    return TRUE;
}

static BOOL emitQuad(struct TriangleBatch* batch, const struct G84ClipVertex corners[4],
    const struct G84TextureCoordinates* first, const struct G84TextureCoordinates* last)
{
    static const UBYTE index[] = { 0, 1, 2, 0, 2, 3 };
    for (unsigned i = 0; i < 6; i += 3) {
        if (!flushBatch(batch, 3)) {
            return FALSE;
        }
        for (unsigned j = i; j < i + 3; ++j) {
            unsigned corner = index[j];
            if (batch->coords) {
                batch->coords[batch->count] = corner == 0 || corner == 3 ? *first : *last;
            }
            batch->vertices[batch->count++] = corners[corner];
        }
    }
    return TRUE;
}

static BOOL appendPoint(struct TriangleBatch* batch, int index)
{
    const MGLVertex* vertex = getVertex(batch, index);
    struct G84ClipVertex p;
    transformVertex(batch, &p, vertex);
    p.rgba = packColor(&vertex->color);
    if (p.w <= 0 || p.x < -p.w || p.x > p.w || p.y < -p.w || p.y > p.w || p.z < -p.w || p.z > p.w) {
        return TRUE;
    }
    GLfloat dx = batch->context->CurrentPointSize * p.w / batch->context->ViewportBox[2];
    GLfloat dy = batch->context->CurrentPointSize * p.w / batch->context->ViewportBox[3];
    struct G84ClipVertex corners[] = { p, p, p, p };
    corners[0].x -= dx; corners[0].y -= dy;
    corners[1].x += dx; corners[1].y -= dy;
    corners[2].x += dx; corners[2].y += dy;
    corners[3].x -= dx; corners[3].y += dy;
    struct G84TextureCoordinates uv;
    if (batch->coords) {
        uv = textureCoordinates(batch->context, vertex);
    }
    return emitQuad(batch, corners, &uv, &uv);
}

static BOOL clipHalfSpace(GLfloat a, GLfloat b, GLfloat* first, GLfloat* last)
{
    if (a < 0) {
        if (b < 0) {
            return FALSE;
        }
        GLfloat t = a / (a - b);
        if (*first < t) {
            *first = t;
        }
    } else if (b < 0) {
        GLfloat t = a / (a - b);
        if (*last > t) {
            *last = t;
        }
    }
    return *first <= *last;
}

static struct G84ClipVertex interpolate(const struct G84ClipVertex* a, const struct G84ClipVertex* b, GLfloat t)
{
    struct G84ClipVertex v = { a->x + (b->x - a->x) * t, a->y + (b->y - a->y) * t,
        a->z + (b->z - a->z) * t, a->w + (b->w - a->w) * t, 0 };
    for (unsigned shift = 0; shift < 32; shift += 8) {
        int ca = a->rgba >> shift & 255, cb = b->rgba >> shift & 255;
        v.rgba |= (ULONG)(ca + (cb - ca) * t + 0.5f) << shift;
    }
    return v;
}

static struct G84TextureCoordinates interpolateUV(struct G84TextureCoordinates a,
    struct G84TextureCoordinates b, GLfloat t)
{
    return (struct G84TextureCoordinates){
        a.s0 + t * (b.s0 - a.s0), a.t0 + t * (b.t0 - a.t0),
        a.s1 + t * (b.s1 - a.s1), a.t1 + t * (b.t1 - a.t1)
    };
}

static BOOL appendLine(struct TriangleBatch* batch, int first, int last)
{
    const MGLVertex* from = getVertex(batch, first);
    const MGLVertex* to = getVertex(batch, last);
    struct G84ClipVertex a, b;
    transformVertex(batch, &a, from);
    transformVertex(batch, &b, to);
    a.rgba = packColor(batch->context->ShadeModel == GL_FLAT ? &to->color : &from->color);
    b.rgba = packColor(&to->color);

    GLfloat begin = 0, end = 1;
    if (!clipHalfSpace(a.w + a.x, b.w + b.x, &begin, &end) || !clipHalfSpace(a.w - a.x, b.w - b.x, &begin, &end) ||
        !clipHalfSpace(a.w + a.y, b.w + b.y, &begin, &end) || !clipHalfSpace(a.w - a.y, b.w - b.y, &begin, &end) ||
        !clipHalfSpace(a.w + a.z, b.w + b.z, &begin, &end) || !clipHalfSpace(a.w - a.z, b.w - b.z, &begin, &end)) {
        return TRUE;
    }
    struct G84ClipVertex p = interpolate(&a, &b, begin), q = interpolate(&a, &b, end);
    if (p.w <= 0 || q.w <= 0) {
        return TRUE;
    }
    GLint width = batch->context->ViewportBox[2], height = batch->context->ViewportBox[3];
    GLfloat dx = (p.x / p.w - q.x / q.w) * width;
    GLfloat dy = (p.y / p.w - q.y / q.w) * height;
    if (dx == 0 && dy == 0) {
        return TRUE;
    }
    /* Aliased OpenGL wide lines replicate fragments along the minor axis. */
    GLfloat offset_x = 0, offset_y = 0;
    if (__builtin_fabsf(dx) >= __builtin_fabsf(dy)) {
        offset_y = batch->context->CurrentLineWidth / height;
    } else {
        offset_x = batch->context->CurrentLineWidth / width;
    }
    struct G84ClipVertex corners[] = { p, q, q, p };
    for (unsigned i = 0; i < 4; ++i) {
        GLfloat sign = i < 2 ? 1 : -1;
        corners[i].x += sign * offset_x * corners[i].w;
        corners[i].y += sign * offset_y * corners[i].w;
    }
    struct G84TextureCoordinates startUV, endUV;
    if (batch->coords) {
        struct G84TextureCoordinates u = textureCoordinates(batch->context, from);
        struct G84TextureCoordinates v = textureCoordinates(batch->context, to);
        startUV = interpolateUV(u, v, begin);
        endUV = interpolateUV(u, v, end);
    }
    return emitQuad(batch, corners, &startUV, &endUV);
}

/* Keep the cull test inside both triangle loops on 68k. */
static inline __attribute__((always_inline)) void cullTriangle(struct TriangleBatch* batch)
{
    if (batch->context->CullFace_State) {
        const struct G84ClipVertex* p = &batch->vertices[batch->count - 3];
        GLfloat orientation = p[0].x * (p[1].y * p[2].w - p[2].y * p[1].w) +
            p[1].x * (p[2].y * p[0].w - p[0].y * p[2].w) + p[2].x * (p[0].y * p[1].w - p[1].y * p[0].w);
        BOOL front = batch->context->CurrentFrontFace == GL_CCW ? orientation > 0 : orientation < 0;
        GLenum face = batch->context->CurrentCullFace;
        if (face == GL_FRONT_AND_BACK || (front && face == GL_FRONT) || (!front && face == GL_BACK)) {
            batch->count -= 3;
        }
    }
}

static BOOL appendTriangle(struct TriangleBatch* batch, int a, int b, int c, int provoking)
{
    if (!flushBatch(batch, 3)) {
        return FALSE;
    }

    const int indices[] = { a, b, c };
    BOOL flat = batch->context->ShadeModel == GL_FLAT;
    ULONG color = flat ? packColor(&getVertex(batch, provoking)->color) : 0;

    for (int i = 0; i < 3; ++i) {
        const MGLVertex* in = getVertex(batch, indices[i]);
        if (batch->coords) {
            batch->coords[batch->count] = textureCoordinates(batch->context, in);
        }
        struct G84ClipVertex* out = &batch->vertices[batch->count++];

        transformVertex(batch, out, in);
        out->rgba = flat ? color : packColor(&in->color);
    }

    cullTriangle(batch);
    return TRUE;
}

static BOOL appendIndexedTriangles(struct TriangleBatch* batch, int count)
{
    enum { CACHE_SIZE = 32 };
    struct {
        int index;
        struct G84ClipVertex clip;
        struct G84TextureCoordinates uv;
    } cache[CACHE_SIZE];

    for (unsigned i = 0; i < CACHE_SIZE; ++i) {
        cache[i].index = -1;
    }

    const MGLVertex* source = batch->context->VertexBuffer;
    for (int i = 2; i < count; i += 3) {
        if (!flushBatch(batch, 3)) {
            return FALSE;
        }

        for (int j = i - 2; j <= i; ++j) {
            int index = batch->indices[j];
            unsigned slot = (unsigned)index % CACHE_SIZE;
            const MGLVertex* in = &source[index];

            if (cache[slot].index != index) {
                cache[slot].index = index;
                transformVertex(batch, &cache[slot].clip, in);
                cache[slot].clip.rgba = packColor(&in->color);
                if (batch->coords) {
                    cache[slot].uv = textureCoordinates(batch->context, in);
                }
            }

            unsigned dst = batch->count++;
            batch->vertices[dst] = cache[slot].clip;
            if (batch->coords) {
                batch->coords[dst] = cache[slot].uv;
            }
        }
        cullTriangle(batch);
    }

    return TRUE;
}

struct StripVertex {
    struct G84ClipVertex clip;
    struct G84TextureCoordinates uv;
};

static void prepareStripVertex(struct TriangleBatch* batch, struct StripVertex* vertex, int index, BOOL color)
{
    const MGLVertex* source = getVertex(batch, index);
    if (batch->coords) {
        vertex->uv = textureCoordinates(batch->context, source);
    }
    transformVertex(batch, &vertex->clip, source);
    vertex->clip.rgba = color ? packColor(&source->color) : 0;
}

static BOOL appendStrip(struct TriangleBatch* batch, int count)
{
    if (count < 3) {
        return TRUE;
    }

    /* A submit callback can reuse the output buffers. Keep the two shared
     * vertices here until their last triangle has been emitted. */
    struct StripVertex corners[3];
    struct StripVertex* edge[2] = { &corners[0], &corners[1] };
    struct StripVertex* next = &corners[2];
    BOOL flat = batch->context->ShadeModel == GL_FLAT;

    prepareStripVertex(batch, edge[0], 0, !flat);
    prepareStripVertex(batch, edge[1], 1, !flat);

    for (int i = 2; i < count; ++i) {
        if (!flushBatch(batch, 3)) {
            return FALSE;
        }
        prepareStripVertex(batch, next, i, TRUE);
        struct G84ClipVertex* out = &batch->vertices[batch->count];
        out[0] = edge[0]->clip;
        out[1] = edge[1]->clip;
        out[2] = next->clip;
        if (flat) {
            out[0].rgba = out[1].rgba = out[2].rgba;
        }

        if (batch->coords) {
            batch->coords[batch->count] = edge[0]->uv;
            batch->coords[batch->count + 1] = edge[1]->uv;
            batch->coords[batch->count + 2] = next->uv;
        }

        batch->count += 3;
        cullTriangle(batch);
        /* Replace the oldest corner, preserving the alternating strip winding. */
        struct StripVertex* previous = edge[i & 1];
        edge[i & 1] = next;
        next = previous;
    }

    return TRUE;
}

BOOL submitGeometry(GLcontext context, GLenum mode, const int* indices, int count, BOOL clip_space,
    struct G84ClipVertex* batch, UWORD capacity, SubmitTriangles submit, APTR data, struct G84TextureCoordinates* coords)
{
    if (!context || !batch || capacity < 3 || !submit || count < 0) {
        return FALSE;
    }

    GLuint available = clip_space ? context->VertexBufferSize : context->VertexBufferPointer;
    if ((count && !context->VertexBuffer) || (!indices && (GLuint)count > available)) {
        return FALSE;
    }
    if (indices) {
        for (int i = 0; i < count; ++i) {
            if ((GLuint)indices[i] >= available) {
                return FALSE;
            }
        }
    }

    struct TriangleBatch stream = { context, indices, clip_space, batch, coords, 0, capacity, submit, data };
    if (!clip_space && !context->CombinedValid) {
        m_CombineMatrices(context);
    }

    switch (mode) {
    case GL_POINTS:
    case GL_LINES:
    case GL_LINE_STRIP:
    case GL_LINE_LOOP:
        if (context->ViewportBox[2] && context->ViewportBox[3]) {
            if (mode == GL_POINTS) {
                for (int i = 0; i < count; ++i) {
                    if (!appendPoint(&stream, i)) {
                        return FALSE;
                    }
                }
            } else {
                for (int i = 1; i < count; i += mode == GL_LINES ? 2 : 1) {
                    if (!appendLine(&stream, i - 1, i)) {
                        return FALSE;
                    }
                }
                if (mode == GL_LINE_LOOP && count > 1 && !appendLine(&stream, count - 1, 0)) {
                    return FALSE;
                }
            }
        }
        break;
    case GL_TRIANGLES:
        if (indices && count >= 6 && context->ShadeModel != GL_FLAT) {
            if (!appendIndexedTriangles(&stream, count)) {
                return FALSE;
            }
        } else {
            for (int i = 2; i < count; i += 3) {
                if (!appendTriangle(&stream, i - 2, i - 1, i, i)) {
                    return FALSE;
                }
            }
        }
        break;
    case GL_TRIANGLE_STRIP:
        if (count == 3) {
            if (!appendTriangle(&stream, 0, 1, 2, 2)) {
                return FALSE;
            }
        } else if (!appendStrip(&stream, count)) {
            return FALSE;
        }
        break;
    case GL_TRIANGLE_FAN:
    case GL_POLYGON:
        for (int i = 2; i < count; ++i) {
            if (!appendTriangle(&stream, 0, i - 1, i, mode == GL_POLYGON ? 0 : i)) {
                return FALSE;
            }
        }
        break;
    case GL_QUADS:
    case GL_QUAD_STRIP:
        for (int i = 3; i < count; i += mode == GL_QUADS ? 4 : 2) {
            int c = mode == GL_QUADS ? i - 1 : i;
            int d = mode == GL_QUADS ? i : i - 1;
            if (!appendTriangle(&stream, i - 3, i - 2, c, i) || !appendTriangle(&stream, i - 3, c, d, i)) {
                return FALSE;
            }
        }
        break;
    default:
        return FALSE;
    }

    return stream.count == 0 || submit(stream.data, stream.vertices, stream.count);
}
