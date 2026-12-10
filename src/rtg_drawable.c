/* SPDX-License-Identifier: MPL-2.0 */
#include "rtg_drawable.h"
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/Picasso96.h>
#include <proto/rtg3d.h>
#include <string.h>

extern const char fixedVertexSource[];
extern const char* const fixedFragmentSources[];

struct RTGImage {
    RTG3DHandle handle;
    ULONG references;
};

struct FixedProgram {
    RTG3DHandle handle;
    LONG samplerLocations[2];
};

struct UploadSlot {
    struct RTGImage* images[2];
    RTG3DHandle buffer;
    RTG3DFence fence;
};

struct RTGDrawable {
    struct Library* registry;
    struct RTG3DBinding binding;
    struct BitMap* destination;
    struct Window* window;
    UWORD width, height;
    struct FixedProgram programs[3];
    struct RTG3DCaps caps;
    RTG3DFence latest;
    struct UploadSlot slots[3];
    unsigned next;
};

static APTR bitmapOwner(struct BitMap* bitmap)
{
    struct RenderInfo ri;
    LONG key = p96LockBitMap(bitmap, (UBYTE*)&ri, sizeof(ri));
    if (!key) {
        return NULL;
    }

    APTR owner = NULL;
    if (p96GetBitMapAttr(bitmap, P96BMA_ISP96) && p96GetBitMapAttr(bitmap, P96BMA_ISONBOARD)) {
        owner = (APTR)p96GetBitMapAttr(bitmap, P96BMA_BOARDMEMBASE);
    }
    p96UnlockBitMap(bitmap, key);
    return owner;
}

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
    o->window = window;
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
        APTR owner = bitmapOwner(bitmap);
        o->destination = AllocBitMap(width, height, GetBitMapAttr(bitmap, BMA_DEPTH),
            BMF_DISPLAYABLE, bitmap);
        if (!owner || !o->destination || bitmapOwner(o->destination) != owner) {
            closeRTGDrawable(o);
            return RTG3D_UNSUPPORTED;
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

void releaseRTGImage(struct RTGDrawable* o, struct RTGImage* image)
{
    if (image && !--image->references) {
        o->binding.operations->destroyResource(o->binding.context, image->handle);
        FreeVec(image);
    }
}

static void releaseSlot(struct RTGDrawable* o, struct UploadSlot* slot)
{
    if (slot->buffer) {
        o->binding.operations->destroyResource(o->binding.context, slot->buffer);
    }
    for (unsigned i = 0; i < 2; ++i) {
        releaseRTGImage(o, slot->images[i]);
    }
    *slot = (struct UploadSlot){0};
}

void closeRTGDrawable(struct RTGDrawable* o)
{
    struct Library* RTG3DBase = o->registry;
    waitRTGDrawable(o);
    for (unsigned i = 0; i < sizeof(o->slots) / sizeof(o->slots[0]); ++i) {
        releaseSlot(o, &o->slots[i]);
    }
    for (unsigned i = 0; i < 3; ++i) {
        if (o->programs[i].handle) {
            o->binding.operations->destroyProgram(o->binding.context, o->programs[i].handle);
        }
    }
    RTG3DClose(&o->binding);
    if (o->window && o->destination) {
        WaitBlit();
        FreeBitMap(o->destination);
    }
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
    ULONG stride, ULONG colorOffset, const struct RTG3DRasterState* raster,
    const void* coordinates, const struct RTGBoundImage* textures, unsigned units)
{
    const struct RTG3DOperations* ops = o->binding.operations;
    APTR ctx = o->binding.context;
    if (units > 2 || units > o->caps.maxTextureUnits || (units && !coordinates) ||
        ((raster->flags & RTG3D_RASTER_DEPTH_TEST) && !hasRTGDepth(o))) {
        return FALSE;
    }
    struct FixedProgram* program = &o->programs[units];
    if (!program->handle) {
        const struct RTG3DShaderSource source[] = {
            {RTG3D_VERTEX_SHADER, strlen(fixedVertexSource), fixedVertexSource},
            {RTG3D_FRAGMENT_SHADER, strlen(fixedFragmentSources[units]), fixedFragmentSources[units]}};
        const struct RTG3DProgramInfo info = {.size = sizeof(info), .sourceCount = 2,
            .sources = source, .glslVersion = 300};
        if (ops->createProgram(ctx, &info, &program->handle) != RTG3D_OK) {
            return FALSE;
        }
        unsigned found = 0;
        for (unsigned i = 0; i < units; ++i) {
            char name[32] = {0};
            struct RTG3DReflection r = {.size = sizeof(r)};
            if (ops->reflect(ctx, program->handle, RTG3D_UNIFORM, i, name, sizeof(name), &r) != RTG3D_OK ||
                r.type != 0x8b5e || r.elements != 1 || r.location < 0) {
                break;
            }
            unsigned unit = !strcmp(name, "firstImage") ? 0 : !strcmp(name, "secondImage") ? 1 : 2;
            if (unit >= units || (found & (1U << unit))) {
                break;
            }
            program->samplerLocations[unit] = r.location;
            found |= 1U << unit;
        }
        if (found != (1U << units) - 1U) {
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
        releaseSlot(o, slot);
    }
    ULONG size = stride * count;
    ULONG uvBytes = units ? 4 * sizeof(float) * count : 0;
    struct RTG3DResourceInfo info = {.size = sizeof(info), .kind = RTG3D_BUFFER, .byteSize = size + uvBytes};
    if (ops->createResource(ctx, &info, &slot->buffer) != RTG3D_OK) {
        return FALSE;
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
    /* The fixed vertex shader's unused texture coordinates can be optimized
     * out. A real float4 is available at offset zero if the linker keeps it. */
    const struct RTG3DVertexAttrib attrs[] = {
        {slot->buffer, 0, 0, stride, 4, 0x1406},
        {slot->buffer, 1, colorOffset, stride, 1, 0x1406},
        {slot->buffer, 2, units ? size : 0, units ? 4 * sizeof(float) : stride, 4, 0x1406}
    };
    struct RTG3DTextureBinding samples[2];
    struct RTG3DUniform uniforms[2];
    ULONG samplerUnits[2] = {0, 1};
    for (unsigned i = 0; i < units; ++i) {
        samples[i] = textures[i].sampler;
        samples[i].unit = i;
        samples[i].image = textures[i].image->handle;
        uniforms[i] = (struct RTG3DUniform){program->samplerLocations[i], 1, sizeof(ULONG), &samplerUnits[i]};
    }
    struct RTG3DBindings b = {.size = sizeof(b), .attribCount = 3, .attribs = attrs,
        .textureCount = units, .textures = samples, .uniformCount = units, .uniforms = uniforms};
    struct RTG3DCommand cmd = {.size = sizeof(cmd), .kind = RTG3D_DRAW,
        .data.draw = {.program = program->handle, .bindings = &b, .raster = raster,
            .primitive = 4, .count = count, .instanceCount = 1}};
    if (!submit(o, &cmd)) {
        return FALSE;
    }
    for (unsigned i = 0; i < units; ++i) {
        slot->images[i] = textures[i].image;
        ++slot->images[i]->references;
    }
    slot->fence = o->latest;
    o->next = (o->next + 1) % (sizeof(o->slots) / sizeof(o->slots[0]));
    return TRUE;
}

BOOL presentRTGDrawable(struct RTGDrawable* o)
{
    struct RTG3DPresentInfo info = {.size = sizeof(info), .bitmap = o->destination,
        .sourceRect = {0, 0, o->width, o->height}, .after = o->latest};
    RTG3DFence fence = 0;
    if (o->window) {
        WaitBlit();
    }
    if (o->binding.operations->present(o->binding.context, &info, &fence) != RTG3D_OK || !fence) {
        return FALSE;
    }
    o->latest = fence;
    if (!waitRTGDrawable(o)) {
        return FALSE;
    }
    if (o->window) {
        struct RastPort src;
        InitRastPort(&src);
        src.BitMap = o->destination;
        struct Window* w = o->window;
        BOOL inner = (w->Flags & WFLG_GIMMEZEROZERO) != 0;
        WORD width = w->Width - w->BorderLeft - w->BorderRight;
        WORD height = w->Height - w->BorderTop - w->BorderBottom;
        if (width > 0 && height > 0) {
            ClipBlit(&src, 0, 0, w->RPort, inner ? 0 : w->BorderLeft, inner ? 0 : w->BorderTop,
                width < o->width ? width : o->width, height < o->height ? height : o->height, 0xc0);
        }
    }
    return TRUE;
}
