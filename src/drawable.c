/* SPDX-License-Identifier: MPL-2.0 */
#include "drawable.h"
#include "rtg_drawable.h"
#include <stddef.h>
#include "fixed_shader.h"

#define __NOLIBBASE__
#include <boardinfo.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <proto/Picasso96.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <utility/hooks.h>

struct WindowDrawable {
    struct ExecBase* sys;
    struct Library* card;
    struct RTGDrawable* provider;
    struct Library* p96;
    struct Library* layers;
    struct GfxBase* graphics;
    struct Window* window;
    struct BitMap* bitmap;
    LONG bitmap_lock;
    unsigned lock_count;
    struct BoardInfo* board;
    struct RenderInfo back;
    struct G84DrawTarget target;
    APTR allocation;
    struct NvidiaBatchFence latest;
    struct NvidiaProgramHandle* fixed[3];
    ULONG (*colors)[4];
    BOOL gpu_failed;
};

/* layers.library DoHookClipRects message, in destination-bitmap coordinates. */
struct ClipMessage {
    struct Layer* layer;
    struct Rectangle bounds;
    LONG offset_x;
    LONG offset_y;
};

struct Presentation {
    struct WindowDrawable* drawable;
    struct Rectangle bounds;
    BOOL completed;
};

struct RTGDrawable* drawableProvider(struct WindowDrawable* drawable)
{
    return drawable->provider;
}

struct G84DrawTarget* windowDrawTarget(struct WindowDrawable* drawable)
{
    return &drawable->target;
}

APTR allocDrawableMemory(struct WindowDrawable* drawable, ULONG size)
{
    if (drawable->provider) {
        struct ExecBase* SysBase = drawable->sys;
        return AllocVec(size, MEMF_ANY);
    }
    return drawable->board->AllocCardMem(drawable->board, size, FALSE, FALSE, 0, NULL, RGBFB_NONE);
}

void freeDrawableMemory(struct WindowDrawable* drawable, APTR memory)
{
    if (drawable->provider) {
        struct ExecBase* SysBase = drawable->sys;
        FreeVec(memory);
        return;
    }
    if (waitDrawableGpu(drawable)) {
        drawable->board->FreeCardMem(drawable->board, memory);
    }
}

struct RenderInfo* lockDrawSurface(struct WindowDrawable* drawable)
{
    if (drawable->provider) {
        return NULL;
    }
    if (drawable->bitmap && !drawable->lock_count) {
        struct Library* P96Base = drawable->p96;
        drawable->bitmap_lock = p96LockBitMap(drawable->bitmap, (UBYTE*)&drawable->back, sizeof(drawable->back));
        if (!drawable->bitmap_lock) {
            return NULL;
        }
        if (nvidiaDrawingBoard(drawable->card, &drawable->back) != drawable->board) {
            p96UnlockBitMap(drawable->bitmap, drawable->bitmap_lock);
            drawable->bitmap_lock = 0;
            return NULL;
        }
    }
    ++drawable->lock_count;
    return &drawable->back;
}

void unlockDrawSurface(struct WindowDrawable* drawable)
{
    if (drawable->lock_count && !--drawable->lock_count && drawable->bitmap_lock) {
        struct Library* P96Base = drawable->p96;
        p96UnlockBitMap(drawable->bitmap, drawable->bitmap_lock);
        drawable->bitmap_lock = 0;
        drawable->back.Memory = NULL;
    }
}

const char* drawableName(const struct WindowDrawable* drawable)
{
    if (drawable && drawable->provider) {
        return "Picasso96 RTG3D";
    }
    return drawable && drawable->board && drawable->board->BoardName ?
        (const char*)drawable->board->BoardName : "NVIDIA";
}

BOOL hasDrawablePipeline(struct WindowDrawable* drawable)
{
    return nvidiaHasRenderInterface(drawable->card);
}

void prepareDrawableQueue(struct WindowDrawable* drawable)
{
    if (drawable->provider || !nvidiaHasAsyncInterface(drawable->card) || nvidiaProgramTarget(drawable->card, &drawable->back) != 0x126) {
        return;
    }

    struct ExecBase* SysBase = drawable->sys;
    drawable->colors = AllocVec(NVIDIA_TRIANGLE_BATCH_MAX * sizeof(*drawable->colors), MEMF_ANY | MEMF_CLEAR);
    if (!drawable->colors) {
        return;
    }

    BOOL ready = FALSE;
    for (unsigned i = 0; i < 3; ++i) {
        drawable->fixed[i] = createFixedShader(drawable->card, &drawable->back, i);
        ready |= drawable->fixed[i] != NULL;
    }
    if (!ready) {
        FreeVec(drawable->colors);
        drawable->colors = NULL;
    }
}

static BOOL retireFence(struct WindowDrawable* drawable, const struct NvidiaBatchFence* fence)
{
    if (nvidiaWaitBatchFence(drawable->card, fence) != NVIDIA_FENCE_COMPLETE) {
        drawable->gpu_failed = TRUE;
        return FALSE;
    }
    return TRUE;
}

BOOL waitDrawableGpu(struct WindowDrawable* drawable)
{
    if (drawable->provider) {
        return waitRTGDrawable(drawable->provider);
    }
    if (drawable->latest.board) {
        retireFence(drawable, &drawable->latest);
        drawable->latest = (struct NvidiaBatchFence){0};
    }
    return !drawable->gpu_failed;
}

BOOL runDrawableCommand(struct WindowDrawable* drawable, const struct G84RenderCommand* cmd)
{
    if (!waitDrawableGpu(drawable) || !lockDrawSurface(drawable)) {
        return FALSE;
    }
    BOOL complete = nvidiaRender(drawable->card, cmd);
    unlockDrawSurface(drawable);
    return complete;
}

static LONG queueFixedDraw(struct WindowDrawable* drawable, const struct G84RenderCommand* cmd,
    struct NvidiaBatchFence* fence)
{
    const struct G84TextureView* textures = cmd->state->textures;
    unsigned units = textures[1].rgba ? 2 : textures[0].rgba ? 1 : 0;
    if (units && (!textures[0].rgba || !cmd->coordinates)) {
        return NVIDIA_QUEUE_REJECTED;
    }
    if (!drawable->fixed[units]) {
        return NVIDIA_QUEUE_REJECTED;
    }

    // Keep a full native float4 accessible at each address in the stream API.
    // The shader reads the packed color from its first lane as integer bits.
    for (unsigned i = 0; i < cmd->count; ++i) {
        drawable->colors[i][0] = cmd->vertices[i].rgba;
    }

    struct NvidiaSampler2D views[2];
    for (unsigned i = 0; i < units; ++i) {
        const struct G84TextureView* view = &textures[i];
        views[i] = (struct NvidiaSampler2D){
            .rgba = view->rgba, .pitch = view->pitch, .width = view->width, .height = view->height,
            .wrap_s = view->clamp_s ? 0x812f : 0x2901, .wrap_t = view->clamp_t ? 0x812f : 0x2901,
            .min_filter = view->min_linear ? 0x2601 : 0x2600,
            .mag_filter = view->mag_linear ? 0x2601 : 0x2600
        };
    }
    const struct NvidiaProgramSamplers samplers = {.fragment = views, .fragment_count = units};
    const struct NvidiaProgramDraw draw = {.state = cmd->state, .program = drawable->fixed[units],
        .vertices = cmd->count, .slots = 3, .primitive = 4};

    // The compiler retains the UV input even in the untextured program.
    static const FLOAT zero[4];
    const struct NvidiaVertexInput inputs[] = {
        {.data = &cmd->vertices->x, .stride = sizeof(*cmd->vertices)},
        {.data = (const FLOAT*)drawable->colors, .stride = sizeof(*drawable->colors)},
        {.data = units ? &cmd->coordinates->s0 : zero, .stride = units ? sizeof(*cmd->coordinates) : 0}
    };
    const struct NvidiaStreamBatchDraw member = {
        .command = {.draw = &draw, .samplers = units ? &samplers : NULL}, .inputs = inputs};

    LONG status;
    do {
        status = nvidiaQueueStreamBatch(drawable->card, &member, 1, fence);
    } while (status == NVIDIA_QUEUE_BUSY && retireFence(drawable, fence));
    return status;
}

static LONG queueClear(struct WindowDrawable* drawable, const struct G84RenderCommand* cmd,
    struct NvidiaBatchFence* fence)
{
    LONG status;
    do {
        status = nvidiaQueueClear(drawable->card, cmd, NULL, fence);
    } while (status == NVIDIA_QUEUE_BUSY && retireFence(drawable, fence));
    return status;
}

BOOL queueDrawableCommand(struct WindowDrawable* drawable, const struct G84RenderCommand* cmd)
{
    if (!drawable->colors) {
        return runDrawableCommand(drawable, cmd);
    }
    if (drawable->gpu_failed || !lockDrawSurface(drawable)) {
        return FALSE;
    }

    struct NvidiaBatchFence fence = {0};
    LONG status = NVIDIA_QUEUE_REJECTED;
    if (cmd->operation == NVIDIA_RENDER_DRAW) {
        status = queueFixedDraw(drawable, cmd, &fence);
    } else if (cmd->operation == NVIDIA_RENDER_CLEAR) {
        status = queueClear(drawable, cmd, &fence);
    }
    unlockDrawSurface(drawable);

    if (status == NVIDIA_QUEUE_ACCEPTED) {
        drawable->latest = fence;
        return TRUE;
    }
    if (status == NVIDIA_QUEUE_REJECTED) {
        return runDrawableCommand(drawable, cmd);
    }

    drawable->gpu_failed = TRUE;
    return FALSE;
}

BOOL drawWindowTriangles(APTR data, const struct G84ClipVertex* vertices, UWORD count)
{
    struct WindowDrawable* drawable = data;
    if (!lockDrawSurface(drawable)) {
        return FALSE;
    }
    BOOL success = nvidiaDrawTriangles(drawable->card, &drawable->target, vertices, count);
    unlockDrawSurface(drawable);
    return success;
}

BOOL resizeWindowDrawable(struct WindowDrawable* drawable, UWORD width, UWORD height)
{
    unsigned bytes = drawable->back.RGBFormat == RGBFB_R5G6B5PC ? 2 : 4;
    ULONG pitch = ((ULONG)width * bytes + 63) & ~63UL;
    if (!width || !height || pitch > 0x7fff || height > 0x7fff) {
        return FALSE;
    }
    if (width == drawable->target.width && height == drawable->target.height) {
        return TRUE;
    }
    if (drawable->provider || drawable->bitmap || drawable->lock_count || !waitDrawableGpu(drawable)) {
        return FALSE;
    }

    struct BoardInfo* board = drawable->board;
    APTR memory = board->AllocCardMem(board, pitch * height + 255, FALSE, FALSE, 0, NULL, RGBFB_NONE);
    if (!memory) {
        return FALSE;
    }

    APTR previous = drawable->allocation;
    drawable->allocation = memory;
    drawable->back.Memory = (APTR)(((ULONG)memory + 255) & ~255UL);
    drawable->back.BytesPerRow = pitch;
    drawable->target.surface = &drawable->back;
    drawable->target.width = width;
    drawable->target.height = height;
    drawable->target.scissor_x = 0;
    drawable->target.scissor_y = 0;
    drawable->target.scissor_width = width;
    drawable->target.scissor_height = height;
    drawable->target.scale[0] = width * 0.5f;
    drawable->target.scale[1] = height * -0.5f;
    drawable->target.scale[2] = 0.5f;
    drawable->target.translate[0] = width * 0.5f;
    drawable->target.translate[1] = height * 0.5f;
    drawable->target.translate[2] = 0.5f;

    if (previous) {
        board->FreeCardMem(board, previous);
    }
    return TRUE;
}

void closeWindowDrawable(struct WindowDrawable* drawable)
{
    if (!drawable) {
        return;
    }

    struct ExecBase* SysBase = drawable->sys;
    if (drawable->provider) {
        closeRTGDrawable(drawable->provider);
        drawable->provider = NULL;
    }
    BOOL retired = waitDrawableGpu(drawable);
    for (unsigned i = 0; i < 3; ++i) {
        nvidiaDeleteProgram(drawable->card, drawable->fixed[i]);
    }
    FreeVec(drawable->colors);
    if (drawable->bitmap_lock) {
        drawable->lock_count = 1;
        unlockDrawSurface(drawable);
    }
    if (drawable->allocation && retired) {
        drawable->board->FreeCardMem(drawable->board, drawable->allocation);
    }
    if (drawable->graphics) {
        CloseLibrary((struct Library*)drawable->graphics);
    }
    if (drawable->layers) {
        CloseLibrary(drawable->layers);
    }
    if (drawable->p96) {
        CloseLibrary(drawable->p96);
    }
    if (drawable->card) {
        CloseLibrary(drawable->card);
    }
    FreeMem(drawable, sizeof(*drawable));
}

static struct WindowDrawable* openDrawable(struct ExecBase* SysBase, struct Window* window, struct BitMap* bitmap, BOOL fullscreen)
{
    if (!bitmap) {
        return NULL;
    }

    struct WindowDrawable* drawable = AllocMem(sizeof(*drawable), MEMF_PUBLIC | MEMF_CLEAR);
    if (!drawable) {
        return NULL;
    }
    drawable->sys = SysBase;
    drawable->window = window;

    drawable->p96 = OpenLibrary("Picasso96API.library", 2);
    drawable->layers = OpenLibrary("layers.library", 39);
    drawable->graphics = (struct GfxBase*)OpenLibrary("graphics.library", 39);
    if (drawable->p96 && drawable->layers && drawable->graphics) {
        struct Library* P96Base = drawable->p96;
        LONG width = window ? window->Width - window->BorderLeft - window->BorderRight :
            (LONG)p96GetBitMapAttr(bitmap, P96BMA_WIDTH);
        LONG height = window ? window->Height - window->BorderTop - window->BorderBottom :
            (LONG)p96GetBitMapAttr(bitmap, P96BMA_HEIGHT);
        if (width > 0 && height > 0 && width <= 32767 && height <= 32767) {
            struct GfxBase* GfxBase = drawable->graphics;
            ULONG mode = window ? GetVPModeID(&window->WScreen->ViewPort) : INVALID_ID;
            LONG rc = openRTGDrawable(bitmap, mode, fullscreen ? NULL : window, width, height, &drawable->provider);
            if (rc == RTG3D_OK) {
                drawable->bitmap = window ? NULL : bitmap;
                drawable->target.width = width;
                drawable->target.height = height;
                drawable->target.surface = &drawable->back;
                return drawable;
            }
            if (rc != RTG3D_NO_PROVIDER) {
                closeWindowDrawable(drawable);
                return NULL;
            }
        }
    }
    drawable->card = OpenLibrary("nvidia.card", 1);
    if (nvidiaHasDrawingInterface(drawable->card) && drawable->p96 && drawable->layers && drawable->graphics) {
        struct Library* P96Base = drawable->p96;
        struct RenderInfo front = {0};
        LONG lock = p96LockBitMap(bitmap, (UBYTE*)&front, sizeof(front));
        if (lock) {
            drawable->board = nvidiaDrawingBoard(drawable->card, &front);
            drawable->back.RGBFormat = front.RGBFormat;
            p96UnlockBitMap(bitmap, lock);
        }
        if (drawable->board && (front.RGBFormat == RGBFB_R5G6B5PC || front.RGBFormat == RGBFB_B8G8R8A8)) {
            if (window) {
                LONG width = window->Width - window->BorderLeft - window->BorderRight;
                LONG height = window->Height - window->BorderTop - window->BorderBottom;
                if (width > 0 && height > 0 && resizeWindowDrawable(drawable, width, height)) {
                    return drawable;
                }
            } else {
                ULONG width = p96GetBitMapAttr(bitmap, P96BMA_WIDTH);
                ULONG height = p96GetBitMapAttr(bitmap, P96BMA_HEIGHT);
                if (width && height && width <= 32767 && height <= 32767) {
                    drawable->bitmap = bitmap;
                    drawable->target.width = width;
                    drawable->target.height = height;
                    drawable->target.surface = &drawable->back;
                    return drawable;
                }
            }
        }
    }

    closeWindowDrawable(drawable);
    return NULL;
}

struct WindowDrawable* openWindowDrawable(struct ExecBase* sys, struct Window* window, BOOL fullscreen)
{
    return window && window->WScreen && window->RPort ? openDrawable(sys, window, window->WScreen->RastPort.BitMap, fullscreen) : NULL;
}

struct WindowDrawable* openBitMapDrawable(struct ExecBase* sys, struct BitMap* bitmap)
{
    return openDrawable(sys, NULL, bitmap, FALSE);
}

void clearWindowDrawable(struct WindowDrawable* drawable, UBYTE red, UBYTE green, UBYTE blue, UBYTE alpha)
{
    struct G84DrawTarget* target = &drawable->target;
    UWORD x = target->scissor_x;
    UWORD y = target->scissor_y;
    if (x >= target->width || y >= target->height || !target->scissor_width || !target->scissor_height) {
        return;
    }

    WORD width = target->scissor_width > target->width - x ? target->width - x : target->scissor_width;
    WORD height = target->scissor_height > target->height - y ? target->height - y : target->scissor_height;
    ULONG pen;
    if (drawable->back.RGBFormat == RGBFB_R5G6B5PC) {
        UWORD packed = ((red * 31U + 127) / 255) << 11 | ((green * 63U + 127) / 255) << 5 | (blue * 31U + 127) / 255;
        pen = __builtin_bswap16(packed);
    } else {
        pen = ((ULONG)blue << 24) | ((ULONG)green << 16) | ((ULONG)red << 8) | alpha;
    }

    if (lockDrawSurface(drawable)) {
        drawable->board->FillRect(drawable->board, &drawable->back, x, y, width, height, pen, 255, drawable->back.RGBFormat);
        unlockDrawSurface(drawable);
    }
}

static ULONG presentClip(struct Hook* hook asm("a0"), const struct ClipMessage* message asm("a1"),
    struct RastPort* port asm("a2"))
{
    struct Presentation* presentation = hook->h_Data;
    struct WindowDrawable* drawable = presentation->drawable;
    struct Library* P96Base = drawable->p96;
    LONG sx = message->layer ? message->offset_x - presentation->bounds.MinX : 0;
    LONG sy = message->layer ? message->offset_y - presentation->bounds.MinY : 0;
    LONG w = message->bounds.MaxX - message->bounds.MinX + 1;
    LONG h = message->bounds.MaxY - message->bounds.MinY + 1;
    if (sx < 0 || sy < 0 || w <= 0 || h <= 0 || sx + w > drawable->target.width || sy + h > drawable->target.height) {
        presentation->completed = FALSE;
        return 0;
    }

    struct RenderInfo dest = {0};
    LONG lock = p96LockBitMap(port->BitMap, (UBYTE*)&dest, sizeof(dest));
    if (lock) {
        BOOL same_board = nvidiaDrawingBoard(drawable->card, &dest) == drawable->board;
        if (same_board && dest.RGBFormat == drawable->back.RGBFormat) {
            drawable->board->BlitRectNoMaskComplete(drawable->board, &drawable->back, &dest, sx, sy,
                message->bounds.MinX, message->bounds.MinY, w, h, 12, dest.RGBFormat);
            p96UnlockBitMap(port->BitMap, lock);
            return 0;
        }
        p96UnlockBitMap(port->BitMap, lock);
    }

    /* Smart-refresh layers may keep obscured pixels in host RAM. The layer
     * hook has already clipped this piece, so target its bitmap directly. */
    struct GfxBase* GfxBase = drawable->graphics;
    struct RastPort backing;
    InitRastPort(&backing);
    backing.BitMap = port->BitMap;
    p96WritePixelArray(&drawable->back, sx, sy, &backing, message->bounds.MinX, message->bounds.MinY, w, h);
    return 0;
}

BOOL presentWindowDrawable(struct WindowDrawable* drawable)
{
    if (drawable->provider) {
        return presentRTGDrawable(drawable->provider);
    }
    if (drawable->bitmap) {
        return TRUE;
    }
    struct Window* window = drawable->window;
    BOOL inner_port = (window->Flags & WFLG_GIMMEZEROZERO) != 0;
    LONG x = inner_port ? 0 : window->BorderLeft;
    LONG y = inner_port ? 0 : window->BorderTop;
    LONG w = window->Width - window->BorderLeft - window->BorderRight;
    LONG h = window->Height - window->BorderTop - window->BorderBottom;
    if (w <= 0 || h <= 0) {
        return TRUE;
    }
    if (w > drawable->target.width) {
        w = drawable->target.width;
    }
    if (h > drawable->target.height) {
        h = drawable->target.height;
    }

    struct Library* LayersBase = drawable->layers;
    struct Presentation presentation = { drawable, { x, y, x + w - 1, y + h - 1 }, TRUE };
    struct Hook hook = { .h_Entry = (APTR)presentClip, .h_Data = &presentation };
    DoHookClipRects(&hook, window->RPort, &presentation.bounds);
    return presentation.completed;
}
