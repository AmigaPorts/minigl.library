/* SPDX-License-Identifier: MPL-2.0 */
#include "rtg_drawable.h"
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/Picasso96.h>
#include <proto/rtg3d.h>
#include <rtg3d/window.h>
#include <string.h>

extern const char fixedVertexSource[];
extern const char sphereVertexSource[];
extern const char* const fixedFragmentSources[];
extern const char* const fixedAlphaFragmentSources[];
extern const char* const fixedFogFragmentSources[2][3];

struct RTGImage {
    RTG3DHandle handle;
    ULONG references;
};

struct FixedProgram {
    RTG3DHandle handle;
    LONG samplerLocations[2];
    LONG environmentLocations[2];
    LONG alphaLocation;
    LONG fogColorLocation, fogParamsLocation;
    LONG combinedLocation;
    LONG modelViewLocation;
    LONG normalLocation;
};

struct UploadSlot {
    struct RTGImage* images[2];
    RTG3DHandle buffer;
    ULONG capacity;
    RTG3DFence fence;
};

/* Slot zero is untextured. Cache only the programs used by this drawable. */
enum {
    SINGLE_PROGRAM = 1,
    DUAL_PROGRAM = SINGLE_PROGRAM + RTG_TEXTURE_MODES,
    SPHERE_PROGRAM = DUAL_PROGRAM + RTG_TEXTURE_MODES * RTG_TEXTURE_MODES,
    PROGRAM_COUNT = SPHERE_PROGRAM + RTG_TEXTURE_MODES
};
enum { ALPHA_VARIANT = 1, FOG_VARIANT = 2, VARIANT_COUNT = 4 };

struct RTGDrawable {
    struct Library* registry;
    struct RTG3DBinding binding;
    struct BitMap* destination;
    struct RTG3DWindow* window;
    UWORD width, height;
    struct FixedProgram* programs[VARIANT_COUNT][PROGRAM_COUNT];
    struct RTG3DCaps caps;
    RTG3DFence latest;
    struct UploadSlot slots[3];
    unsigned next;
};

LONG openRTGDrawable(struct BitMap* bitmap, ULONG mode, struct Window* window, UWORD width,
    UWORD height, struct RTGDrawable** result)
{
    *result = NULL;
    struct Library* RTG3DBase = OpenLibrary("rtg3d.library", RTG3D_ABI_VERSION);
    if (!RTG3DBase) {
        return RTG3D_NO_PROVIDER;
    }
    struct RTGDrawable* o = AllocVec(sizeof(*o), MEMF_ANY | MEMF_CLEAR);
    if (!o) {
        CloseLibrary(RTG3DBase);
        return RTG3D_NO_MEMORY;
    }
    o->registry = RTG3DBase;
    o->width = width;
    o->height = height;
    o->binding.size = sizeof(o->binding);
    o->binding.abiVersion = RTG3D_ABI_VERSION;
    struct RTG3DOpenInfo info = {.size = sizeof(info), .abiVersion = RTG3D_ABI_VERSION,
        .bitmap = bitmap, .modeID = mode,
        .drawableWidth = width, .drawableHeight = height};
    LONG rc = RTG3DOpen(&info, &o->binding);
    if (rc != RTG3D_OK) {
        FreeVec(o);
        CloseLibrary(RTG3DBase);
        return rc;
    }

    o->caps.size = sizeof(o->caps);
    rc = o->binding.operations->getCaps(o->binding.context, &o->caps);
    if (rc || !o->caps.maxColorAttachments || o->caps.maxVertexAttributes < 3) {
        closeRTGDrawable(o);
        return rc ? rc : RTG3D_UNSUPPORTED;
    }

    if (window) {
        o->window = rtg3dAllocWindow(window, &o->binding, o->caps.features, width, height);
        if (!o->window) {
            closeRTGDrawable(o);
            return RTG3D_NO_MEMORY;
        }
    } else {
        o->destination = bitmap;
    }
    *result = o;
    return RTG3D_OK;
}

BOOL waitRTGDrawable(struct RTGDrawable* o)
{
    return !o->latest || o->binding.operations->wait(o->binding.context, o->latest) == RTG3D_OK;
}

BOOL hasRTGDepth(const struct RTGDrawable* o)
{
    return (o->caps.features & RTG3D_CAP_DEPTH_STENCIL) != 0;
}

BOOL hasRTGDepthBias(const struct RTGDrawable* o)
{
    return (o->caps.features & RTG3D_CAP_DEPTH_BIAS) != 0;
}

struct RTGImage* createRTGImage(struct RTGDrawable* o, const struct RTGImageLevel* levels, unsigned count)
{
    const struct RTG3DOperations* ops = o->binding.operations;
    struct RTGImage* image = AllocVec(sizeof(*image), MEMF_ANY | MEMF_CLEAR);
    if (!image) {
        return NULL;
    }

    struct RTG3DResourceInfo info = {.size = sizeof(info), .kind = RTG3D_IMAGE,
        .width = levels[0].width, .height = levels[0].height, .levels = count, .format = 0x8058};
    if (ops->createResource(o->binding.context, &info, &image->handle) != RTG3D_OK) {
        FreeVec(image);
        return NULL;
    }
    image->references = 1;
    for (unsigned i = 0; i < count; ++i) {
        struct RTG3DTransfer transfer = {.size = sizeof(transfer), .resource = image->handle,
            .level = i, .width = levels[i].width, .height = levels[i].height, .rowBytes = levels[i].pitch,
            .byteCount = (levels[i].height - 1) * levels[i].pitch + levels[i].width * 4,
            .data = levels[i].data};
        if (ops->upload(o->binding.context, &transfer) != RTG3D_OK) {
            releaseRTGImage(o, image);
            return NULL;
        }
    }
    return image;
}

void retainRTGImage(struct RTGImage* image)
{
    ++image->references;
}

void releaseRTGImage(struct RTGDrawable* o, struct RTGImage* image)
{
    if (image && !--image->references) {
        o->binding.operations->destroyResource(o->binding.context, image->handle);
        FreeVec(image);
    }
}

static void releaseSlotImages(struct RTGDrawable* o, struct UploadSlot* slot)
{
    for (unsigned i = 0; i < 2; ++i) {
        releaseRTGImage(o, slot->images[i]);
        slot->images[i] = NULL;
    }
    slot->fence = 0;
}

void closeRTGDrawable(struct RTGDrawable* o)
{
    struct Library* RTG3DBase = o->registry;
    waitRTGDrawable(o);
    for (unsigned i = 0; i < sizeof(o->slots) / sizeof(o->slots[0]); ++i) {
        struct UploadSlot* slot = &o->slots[i];
        releaseSlotImages(o, slot);
        if (slot->buffer) {
            o->binding.operations->destroyResource(o->binding.context, slot->buffer);
        }
    }
    for (unsigned variant = 0; variant < VARIANT_COUNT; ++variant) {
        for (unsigned i = 0; i < PROGRAM_COUNT; ++i) {
            struct FixedProgram* program = o->programs[variant][i];
            if (program) {
                if (program->handle) {
                    o->binding.operations->destroyProgram(o->binding.context, program->handle);
                }
                FreeVec(program);
            }
        }
    }
    RTG3DClose(&o->binding);
    rtg3dFreeWindow(o->window);
    FreeVec(o);
    CloseLibrary(RTG3DBase);
}

LONG readRTGDrawable(struct RTGDrawable* o, UBYTE** pixels, ULONG* pitch)
{
    if (!(o->caps.features & RTG3D_CAP_DRAWABLE_READBACK)) {
        return RTG3D_UNSUPPORTED;
    }

    ULONG rowBytes = (ULONG)o->width * 4;
    if (!rowBytes || !o->height || o->height > ~0UL / rowBytes) {
        return RTG3D_INVALID;
    }

    struct ExecBase* SysBase = *(struct ExecBase**)4;
    ULONG byteCount = rowBytes * o->height;
    UBYTE* data = AllocVec(byteCount, MEMF_ANY);
    if (!data) {
        return RTG3D_NO_MEMORY;
    }

    const struct RTG3DTransfer transfer = {.size = sizeof(transfer), .resource = RTG3D_DEFAULT_DRAWABLE,
        .width = o->width, .height = o->height, .rowBytes = rowBytes, .byteCount = byteCount, .data = data};
    LONG rc = o->binding.operations->readback(o->binding.context, &transfer);
    if (rc != RTG3D_OK) {
        FreeVec(data);
        return rc;
    }

    // The existing MiniGL color packer accepts a top-down BGRA surface.
    ULONG* words = (ULONG*)data;
    for (ULONG row = 0; row < (o->height + 1U) / 2; ++row) {
        ULONG* first = words + row * o->width;
        ULONG* last = words + (o->height - 1 - row) * o->width;

        for (ULONG x = 0; x < o->width; ++x) {
            ULONG lo = first[x], hi = last[x];
            first[x] = (hi & 0x00ff00ffUL) | ((hi & 0xff000000UL) >> 16) | ((hi & 0x0000ff00UL) << 16);
            last[x] = (lo & 0x00ff00ffUL) | ((lo & 0xff000000UL) >> 16) | ((lo & 0x0000ff00UL) << 16);
        }
    }

    *pixels = data;
    *pitch = rowBytes;
    return RTG3D_OK;
}

static BOOL submit(struct RTGDrawable* o, const struct RTG3DCommand* command)
{
    RTG3DFence fence = 0;
    LONG rc = o->binding.operations->submit(o->binding.context, command, 1, &fence);
    if (rc == RTG3D_BUSY && o->latest && waitRTGDrawable(o)) {
        rc = o->binding.operations->submit(o->binding.context, command, 1, &fence);
    }
    if (rc != RTG3D_OK || !fence) {
        return FALSE;
    }
    o->latest = fence;
    return TRUE;
}

BOOL clearRTGDrawable(struct RTGDrawable* o, const struct RTG3DClear* clear)
{
    struct RTG3DCommand cmd = {.size = sizeof(cmd), .kind = RTG3D_CLEAR, .data.clear = *clear};
    return submit(o, &cmd);
}

BOOL drawRTGTriangles(struct RTGDrawable* o, const void* vertices, UWORD count,
    const UWORD* indices, UWORD indexCount, ULONG stride, ULONG colorOffset,
    const struct RTGFixedState* state,
    const void* coordinates, const struct RTGBoundImage* textures, unsigned units)
{
    const struct RTG3DOperations* ops = o->binding.operations;
    APTR ctx = o->binding.context;
    const struct RTG3DRasterState* raster = &state->depth.raster;
    if (units > 2 || units > o->caps.maxTextureUnits || (units && !coordinates) ||
        ((raster->flags & RTG3D_RASTER_DEPTH_TEST) && !hasRTGDepth(o))) {
        return FALSE;
    }
    unsigned alpha = !!state->alphaTest;
    const struct RTGSphereTransform* sphere = state->sphere;
    if (sphere && units != 1) {
        return FALSE;
    }

    unsigned fogStart = units + alpha + (sphere ? 3 : 0);
    unsigned uniformCount = fogStart + (state->fog ? 2 : 0);
    unsigned variant = (alpha ? ALPHA_VARIANT : 0) | (state->fog ? FOG_VARIANT : 0);
    unsigned environment[2] = {0};
    unsigned modes = 0;
    for (unsigned i = 0; i < units; ++i) {
        if ((unsigned)textures[i].mode >= RTG_TEXTURE_MODES) {
            return FALSE;
        }
        modes += textures[i].mode * (i ? RTG_TEXTURE_MODES : 1);
        if (textures[i].mode == RTG_BLEND) {
            environment[i] = uniformCount++;
        }
    }

    unsigned base = sphere ? SPHERE_PROGRAM : units == 2 ? DUAL_PROGRAM : units ? SINGLE_PROGRAM : 0;
    struct FixedProgram* program = o->programs[variant][base + modes];
    if (!program) {
        program = AllocVec(sizeof(*program), MEMF_ANY | MEMF_CLEAR);
        if (!program) {
            return FALSE;
        }
        o->programs[variant][base + modes] = program;
    }
    if (!program->handle) {
        const char* vertex = sphere ? sphereVertexSource : fixedVertexSource;
        const char* fragment = state->fog ? fixedFogFragmentSources[alpha][units] :
            alpha ? fixedAlphaFragmentSources[units] : fixedFragmentSources[units];
        char* generated = NULL;
        if (modes) {
            generated = createEnvironmentShader(textures, units, alpha, state->fog);
            if (!generated) {
                return FALSE;
            }
            fragment = generated;
        }

        const struct RTG3DShaderSource source[] = {
            {RTG3D_VERTEX_SHADER, strlen(vertex), vertex},
            {RTG3D_FRAGMENT_SHADER, strlen(fragment), fragment}};
        const struct RTG3DProgramInfo info = {.size = sizeof(info), .sourceCount = 2,
            .sources = source, .glslVersion = 300};
        LONG status = ops->createProgram(ctx, &info, &program->handle);
        if (generated) {
            FreeVec(generated);
        }
        if (status != RTG3D_OK) {
            program->handle = 0;
            return FALSE;
        }
        unsigned found = 0;
        for (unsigned i = 0; i < uniformCount; ++i) {
            char name[32] = {0};
            struct RTG3DReflection r = {.size = sizeof(r)};
            if (ops->reflect(ctx, program->handle, RTG3D_UNIFORM, i, name, sizeof(name), &r) != RTG3D_OK ||
                r.elements != 1 || r.location < 0) {
                break;
            }
            if (r.type == 0x8b52) {
                unsigned env = !strcmp(name, "firstEnv") ? 0 : !strcmp(name, "secondEnv") ? 1 : 2;
                if (env < units && environment[env]) {
                    program->environmentLocations[env] = r.location;
                    found |= 1U << environment[env];
                    continue;
                }
            }
            if (state->fog && r.type == 0x8b52 && !strcmp(name, "fogColor")) {
                program->fogColorLocation = r.location;
                found |= 1U << fogStart;
                continue;
            }
            if (state->fog && r.type == 0x8b52 && !strcmp(name, "fogParams")) {
                program->fogParamsLocation = r.location;
                found |= 1U << (fogStart + 1);
                continue;
            }
            if (alpha && r.type == 0x8b52 && !strcmp(name, "alphaTest")) {
                program->alphaLocation = r.location;
                found |= 1U << units;
                continue;
            }

            if (sphere && r.type == 0x8b5c && !strcmp(name, "combined")) {
                program->combinedLocation = r.location;
                found |= 1U << (units + alpha);
                continue;
            }
            if (sphere && r.type == 0x8b5c && !strcmp(name, "modelView")) {
                program->modelViewLocation = r.location;
                found |= 1U << (units + alpha + 1);
                continue;
            }
            if (sphere && r.type == 0x8b5b && !strcmp(name, "normalMatrix")) {
                program->normalLocation = r.location;
                found |= 1U << (units + alpha + 2);
                continue;
            }

            unsigned unit = !strcmp(name, "firstImage") ? 0 : !strcmp(name, "secondImage") ? 1 : 2;
            if (r.type != 0x8b5e || unit >= units || (found & (1U << unit))) {
                break;
            }
            program->samplerLocations[unit] = r.location;
            found |= 1U << unit;
        }
        if (found != (1U << uniformCount) - 1U) {
            ops->destroyProgram(ctx, program->handle);
            program->handle = 0;
            return FALSE;
        }
    }
    struct UploadSlot* slot = &o->slots[o->next];
    if (slot->buffer) {
        if (slot->fence && ops->poll(ctx, slot->fence) != RTG3D_OK &&
            ops->wait(ctx, slot->fence) != RTG3D_OK) {
            return FALSE;
        }
        releaseSlotImages(o, slot);
    }
    ULONG size = stride * count;
    ULONG uvBytes = units ? 4 * sizeof(float) * count : 0;
    ULONG indexBytes = indexCount * sizeof(*indices);
    ULONG total = size + uvBytes + indexBytes;
    if (total > slot->capacity) {
        if (slot->buffer) {
            ops->destroyResource(ctx, slot->buffer);
            slot->buffer = 0;
            slot->capacity = 0;
        }

        struct RTG3DResourceInfo info = {.size = sizeof(info), .kind = RTG3D_BUFFER, .byteSize = total};
        if (ops->createResource(ctx, &info, &slot->buffer) != RTG3D_OK) {
            return FALSE;
        }
        slot->capacity = info.byteSize;
    }
    struct RTG3DTransfer transfer = {.size = sizeof(transfer), .resource = slot->buffer,
        .data = (APTR)vertices, .byteCount = size};
    if (ops->upload(ctx, &transfer) != RTG3D_OK) {
        return FALSE;
    }

    if (units) {
        transfer.offset = size;
        transfer.data = (APTR)coordinates;
        transfer.byteCount = uvBytes;
        if (ops->upload(ctx, &transfer) != RTG3D_OK) {
            return FALSE;
        }
    }
    if (indexCount) {
        transfer.offset = size + uvBytes;
        transfer.data = (APTR)indices;
        transfer.byteCount = indexBytes;
        if (ops->upload(ctx, &transfer) != RTG3D_OK) {
            return FALSE;
        }
    }

    /* The fixed vertex shader's unused texture coordinates can be optimized
     * out. A real float4 is available at offset zero if the linker keeps it. */
    const struct RTG3DVertexAttrib attrs[] = {
        {slot->buffer, 0, 0, stride, 4, 0x1406},
        {slot->buffer, 1, colorOffset, stride, 1, 0x1406},
        {slot->buffer, 2, units ? size : 0, units ? 4 * sizeof(float) : stride, 4, 0x1406}
    };
    struct RTG3DTextureBinding samples[2];
    struct RTG3DUniform uniforms[8];
    ULONG samplerUnits[2] = {0, 1};
    for (unsigned i = 0; i < units; ++i) {
        if (environment[i]) {
            uniforms[environment[i]] = (struct RTG3DUniform){program->environmentLocations[i], 1,
                sizeof(textures[i].environment), textures[i].environment};
        }
        samples[i] = textures[i].sampler;
        samples[i].unit = i;
        samples[i].image = textures[i].image->handle;
        uniforms[i] = (struct RTG3DUniform){program->samplerLocations[i], 1, sizeof(ULONG), &samplerUnits[i]};
    }
    if (alpha) {
        uniforms[units] = (struct RTG3DUniform){program->alphaLocation, 1, sizeof(state->alpha), state->alpha};
    }
    if (sphere) {
        /* MiniGL stores the inverse rotation row by row. As a column-major
         * GLSL matrix these same nine floats are its inverse transpose. */
        uniforms[units + alpha] = (struct RTG3DUniform){program->combinedLocation, 1,
            sizeof(sphere->combined), sphere->combined};
        uniforms[units + alpha + 1] = (struct RTG3DUniform){program->modelViewLocation, 1,
            sizeof(sphere->modelView), sphere->modelView};
        uniforms[units + alpha + 2] = (struct RTG3DUniform){program->normalLocation, 1,
            sizeof(sphere->normal), sphere->normal};
    }
    if (state->fog) {
        uniforms[fogStart] = (struct RTG3DUniform){program->fogColorLocation, 1,
            sizeof(state->fogColor), state->fogColor};
        uniforms[fogStart + 1] = (struct RTG3DUniform){program->fogParamsLocation, 1,
            sizeof(state->fogParams), state->fogParams};
    }
    struct RTG3DBindings b = {.size = sizeof(b), .attribCount = 3, .attribs = attrs,
        .textureCount = units, .textures = samples, .uniformCount = uniformCount, .uniforms = uniforms};
    struct RTG3DCommand cmd = {.size = sizeof(cmd), .kind = RTG3D_DRAW,
        .data.draw = {.program = program->handle, .bindings = &b, .raster = raster,
            .primitive = 4, .count = indexCount ? indexCount : count, .instanceCount = 1,
            .indexBuffer = indexCount ? slot->buffer : 0, .indexOffset = indexCount ? size + uvBytes : 0,
            .indexType = indexCount ? 0x1403 : 0}};
    if (!submit(o, &cmd)) {
        return FALSE;
    }
    for (unsigned i = 0; i < units; ++i) {
        slot->images[i] = textures[i].image;
        retainRTGImage(slot->images[i]);
    }
    slot->fence = o->latest;
    o->next = (o->next + 1) % (sizeof(o->slots) / sizeof(o->slots[0]));
    return TRUE;
}

BOOL presentRTGDrawable(struct RTGDrawable* o, BOOL deferWait)
{
    if (o->window) {
        return rtg3dPresentWindow(o->window, &o->latest) == RTG3D_OK;
    }

    struct RTG3DPresentInfo info = {.size = sizeof(info), .bitmap = o->destination,
        .sourceRect = {0, 0, o->width, o->height}, .after = o->latest};
    RTG3DFence fence = 0;
    const struct RTG3DOperations* ops = o->binding.operations;
    LONG rc = ops->present(o->binding.context, &info, &fence);
    if (rc == RTG3D_BUSY && o->latest && waitRTGDrawable(o)) {
        rc = ops->present(o->binding.context, &info, &fence);
    }
    if (rc != RTG3D_OK || !fence) {
        return FALSE;
    }

    o->latest = fence;
    return deferWait || waitRTGDrawable(o);
}
