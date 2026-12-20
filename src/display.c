/* The Hyperion MiniGL Open Source License applies to this frontend. */
#include "context.h"
#include "rtg_drawable.h"

#include <boardinfo.h>
#include <cybergraphx/cybergraphics.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/Picasso96.h>
#include <proto/rtg3d.h>
#include <string.h>

extern void dl_FreeAll(void);
struct Library* P96Base;

static void* allocArray(unsigned count, unsigned size)
{
    if (!count || count > 0x7fffffffUL / size) {
        return NULL;
    }
    return AllocVec(count * size, MEMF_ANY | MEMF_CLEAR);
}

static BOOL allocatePendingGeometry(struct NvidiaContext* nv)
{
    /* A strip or fan adds at most three indices per input vertex. Keep the
     * complete upload within 128 KiB, including both texture coordinate sets. */
    const unsigned row = sizeof(*nv->pending_vertices) + sizeof(*nv->pending_coordinates) +
        3 * sizeof(*nv->pending_indices);
    unsigned capacity = nv->gl.inputWindow && drawableProvider(nv->drawable) ?
        (128 * 1024) / row : NVIDIA_TRIANGLE_BATCH_MAX;

    nv->pending_vertices = allocArray(capacity, row);
    if (!nv->pending_vertices && capacity > NVIDIA_TRIANGLE_BATCH_MAX) {
        capacity = NVIDIA_TRIANGLE_BATCH_MAX;
        nv->pending_vertices = allocArray(capacity, row);
    }
    if (!nv->pending_vertices) {
        return FALSE;
    }

    nv->pending_capacity = capacity;
    nv->pending_coordinates = (void*)(nv->pending_vertices + capacity);
    nv->pending_indices = (void*)(nv->pending_coordinates + capacity);
    return TRUE;
}

static struct NvidiaContext* createContext(struct WindowDrawable* draw, struct Window* window)
{
    if (!draw) {
        return NULL;
    }
    struct NvidiaContext* nv = AllocVec(sizeof(*nv), MEMF_ANY | MEMF_CLEAR);
    if (!nv) {
        closeWindowDrawable(draw);
        return NULL;
    }

    GLcontext gl = &nv->gl;
    nv->drawable = draw;
    gl->v3dWindow = gl->inputWindow = window;
    gl->VertexBufferSize = contextOptions.vertex_count;
    gl->textureObjectCount = contextOptions.texture_count;
    gl->VertexBuffer = allocArray(gl->VertexBufferSize, sizeof(*gl->VertexBuffer));
    gl->NormalBuffer = allocArray(gl->VertexBufferSize, sizeof(*gl->NormalBuffer));
    gl->ElementIndex = allocArray(gl->VertexBufferSize, sizeof(*gl->ElementIndex));
    gl->ElementTexS = allocArray(gl->VertexBufferSize, sizeof(*gl->ElementTexS));
    gl->ElementTexT = allocArray(gl->VertexBufferSize, sizeof(*gl->ElementTexT));
    gl->textureObjects = allocArray(gl->textureObjectCount, sizeof(*gl->textureObjects));
    gl->GeneratedTextures = allocArray(gl->textureObjectCount, sizeof(*gl->GeneratedTextures));
    gl->PaletteData = allocArray(256, 4);
    if (!gl->VertexBuffer || !gl->NormalBuffer || !gl->ElementIndex || !gl->ElementTexS || !gl->ElementTexT ||
        !gl->textureObjects || !gl->GeneratedTextures || !gl->PaletteData || !allocatePendingGeometry(nv)) {
        MGLDeleteContext(gl);
        return NULL;
    }

    initContextState(gl);
    const struct G84DrawTarget* target = windowDrawTarget(draw);
    gl->backend.width = target->width;
    gl->backend.height = target->height;
    /* G84 supports a floating-point 32-bit attachment for both requested precisions. */
    gl->backend.zbuffer_bits = 32;
    GLDepthRange(gl, 0.0, 1.0);
    GLViewport(gl, 0, 0, target->width, target->height);
    GLScissor(gl, 0, 0, target->width, target->height);
    if (window && gl->RequestedBuffers >= 2) {
        prepareDrawableQueue(draw);
    }
    return nv;
}

void* MGLCreateContextFromWindow(struct Window* window)
{
    return createContext(openWindowDrawable(SysBase, window, FALSE), window);
}

void* MGLCreateContextFromBitMap(struct BitMap* bitmap)
{
    return createContext(openBitMapDrawable(SysBase, bitmap), NULL);
}

static struct NvidiaContext* openMode(ULONG mode, int width, int height)
{
    if (width <= 0 || width > 32767 || height <= 0 || height > 32767) {
        return NULL;
    }
    struct Screen* screen;
    BOOL windowed = mode == MGL_SM_WINDOWMODE;
    if (windowed) {
        screen = LockPubScreen(NULL);
    } else {
        screen = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Width, width, SA_Height, height,
            SA_Depth, p96GetModeIDAttr(mode, P96IDA_DEPTH), SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_END);
    }
    if (!screen) {
        return NULL;
    }
    if (!windowed && (ULONG)GetVPModeID(&screen->ViewPort) != mode) {
        CloseScreen(screen);
        return NULL;
    }

    struct Window* window = OpenWindowTags(NULL, WA_CustomScreen, screen, WA_InnerWidth, width,
        WA_InnerHeight, height, WA_Title, windowed ? (ULONG)"MiniGL" : 0, WA_DragBar, windowed, WA_DepthGadget, windowed,
        WA_CloseGadget, windowed, WA_Borderless, !windowed, WA_Backdrop, !windowed, WA_Activate, TRUE,
        WA_RMBTrap, TRUE, WA_ReportMouse, TRUE, TAG_END);
    /* Only a private fullscreen window may present directly to its screen. */
    BOOL fullscreen = !windowed && window && !window->LeftEdge && !window->TopEdge &&
        window->Width == screen->Width && window->Height == screen->Height;
    struct NvidiaContext* nv = createContext(openWindowDrawable(SysBase, window, fullscreen), window);
    if (nv) {
        nv->owned_window = window;
        if (!windowed) {
            nv->owned_screen = screen;
        }
    } else if (window) {
        CloseWindow(window);
    }
    if (windowed) {
        UnlockPubScreen(NULL, screen);
    } else if (!nv) {
        CloseScreen(screen);
    }
    return nv;
}

static BOOL supportedFormat(ULONG id)
{
    if (!p96GetModeIDAttr(id, P96IDA_ISP96)) {
        return FALSE;
    }
    RGBFTYPE format = p96GetModeIDAttr(id, P96IDA_RGBFORMAT);
    return format == RGBFB_R5G6B5PC || format == RGBFB_B8G8R8A8;
}

static struct Library* openModeRegistry(void)
{
    struct Library* registry = OpenLibrary("rtg3d.library", RTG3D_ABI_VERSION);
    if (registry && (registry->lib_NegSize < 54 ||
        (registry->lib_Version == 1 && registry->lib_Revision < 1))) {
        CloseLibrary(registry);
        return NULL;
    }
    return registry;
}

static BOOL supportedMode(struct Library* RTG3DBase, ULONG id)
{
    if (!supportedFormat(id)) {
        return FALSE;
    }

    return RTG3DBase && RTG3DQueryMode(id) == RTG3D_OK;
}

GLint mglGetSupportedScreenModes(MGLScreenModeCallback callback)
{
    if (!callback) {
        return MGL_SM_BESTMODE;
    }
    /* P96's default size limits can omit registered modes such as 1920x1080. */
    struct List* list = p96AllocModeListTags(P96MA_MaxWidth, 32767, P96MA_MaxHeight, 32767,
        P96MA_FormatsAllowed, RGBFF_R5G6B5PC | RGBFF_B8G8R8A8, TAG_END);
    ULONG result = MGL_SM_BESTMODE;
    if (list) {
        struct Library* registry = openModeRegistry();
        for (struct Node* node = list->lh_Head; node->ln_Succ; node = node->ln_Succ) {
            struct P96Mode* mode = (struct P96Mode*)node;
            if (supportedMode(registry, mode->DisplayID)) {
                MGLScreenMode info = { .id = mode->DisplayID, .width = mode->Width, .height = mode->Height,
                    .bit_depth = mode->Depth };
                strncpy(info.mode_name, mode->Description, sizeof(info.mode_name) - 1);
                if (callback(&info)) {
                    result = mode->DisplayID;
                    break;
                }
            }
        }
        if (registry) {
            CloseLibrary(registry);
        }
        p96FreeModeList(list);
    }
    return result;
}

void* MGLCreateContext(int x, int y, int width, int height)
{
    ULONG id = MGL_SM_WINDOWMODE;
    if (!contextOptions.window) {
        struct List* list = p96AllocModeListTags(P96MA_MinWidth, width, P96MA_MinHeight, height,
            P96MA_MaxWidth, 32767, P96MA_MaxHeight, 32767,
            P96MA_FormatsAllowed, RGBFF_R5G6B5PC | RGBFF_B8G8R8A8, TAG_END);
        ULONG best = ~0UL;
        id = MGL_SM_BESTMODE;
        if (list) {
            struct Library* registry = openModeRegistry();
            for (struct Node* node = list->lh_Head; node->ln_Succ; node = node->ln_Succ) {
                struct P96Mode* mode = (struct P96Mode*)node;
                if (mode->Width < width || mode->Height < height || !supportedMode(registry, mode->DisplayID)) {
                    continue;
                }
                ULONG size = (ULONG)mode->Width * mode->Height;
                if (size < best || (size == best && mode->Depth == contextOptions.pixel_depth)) {
                    id = mode->DisplayID;
                    best = size;
                }
            }
            if (registry) {
                CloseLibrary(registry);
            }
            p96FreeModeList(list);
        }
        if (id == MGL_SM_BESTMODE) {
            return NULL;
        }
    }
    struct NvidiaContext* nv = openMode(id, width, height);
    if (nv) {
        GLViewport(&nv->gl, x, y, width, height);
    }
    return nv;
}

void* MGLCreateContextFromID(GLint id, GLint* width, GLint* height)
{
    if (!width || !height) {
        return NULL;
    }
    if (id == MGL_SM_WINDOWMODE || (ULONG)id == MGL_SM_BESTMODE) {
        if (*width <= 0 || *height <= 0) {
            return NULL;
        }
        if (id == MGL_SM_WINDOWMODE) {
            return openMode(id, *width, *height);
        }
        return MGLCreateContext(0, 0, *width, *height);
    }

    *width = *height = 0;
    if (!supportedFormat(id)) {
        return NULL;
    }
    int w = p96GetModeIDAttr(id, P96IDA_WIDTH), h = p96GetModeIDAttr(id, P96IDA_HEIGHT);
    struct NvidiaContext* nv = openMode(id, w, h);
    if (nv) {
        *width = w;
        *height = h;
    }
    return nv;
}

void MGLDeleteContext(GLcontext gl)
{
    if (!gl) {
        return;
    }
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (mini_CurrentContext == gl) {
        mini_CurrentContext = NULL;
    }
    releaseRenderStorage(nv);
    freeContextTextures(gl);
    dl_FreeAll();
    MGLClearPointer(gl);
    FreeVec(nv->pending_vertices);
    FreeVec(gl->PaletteData);
    FreeVec(gl->GeneratedTextures);
    FreeVec(gl->textureObjects);
    FreeVec(gl->ElementTexT);
    FreeVec(gl->ElementTexS);
    FreeVec(gl->ElementIndex);
    FreeVec(gl->NormalBuffer);
    FreeVec(gl->VertexBuffer);
    closeWindowDrawable(nv->drawable);
    if (nv->owned_window) {
        CloseWindow(nv->owned_window);
    }
    if (nv->owned_screen) {
        CloseScreen(nv->owned_screen);
    }
    FreeVec(nv);
}

void* MGLGetWindowHandle(GLcontext gl) { return gl->inputWindow; }
void* MGLGetInputWindowHandle(GLcontext gl) { return gl->inputWindow; }

void MGLSetPointer(GLcontext gl)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (gl->inputWindow) {
        if (!nv->blank_pointer) {
            nv->blank_pointer = AllocVec(6 * sizeof(UWORD), MEMF_CHIP | MEMF_CLEAR);
        }
        if (nv->blank_pointer) {
            SetPointer(gl->inputWindow, nv->blank_pointer, 1, 1, 0, 0);
        }
    }
}

void MGLClearPointer(GLcontext gl)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (gl->inputWindow && nv->blank_pointer) {
        ClearPointer(gl->inputWindow);
        FreeVec(nv->blank_pointer);
        nv->blank_pointer = NULL;
    }
}

GLboolean MGLResizeContext(GLcontext gl, GLsizei width, GLsizei height)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (width <= 0 || width > 32767 || height <= 0 || height > 32767) {
        GLFlagError(gl, 1, GL_INVALID_VALUE);
        return GL_FALSE;
    }
    if (!submitPendingTriangles(nv) || !resizeWindowDrawable(nv->drawable, width, height)) {
        return GL_FALSE;
    }
    releaseRenderStorage(nv);
    gl->backend.width = width;
    gl->backend.height = height;
    GLViewport(gl, 0, 0, width, height);
    GLScissor(gl, 0, 0, width, height);
    return GL_TRUE;
}

GLboolean MGLLockDisplay(GLcontext gl)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (!gl->v3dLocked && !lockDrawSurface(nv->drawable)) {
        return GL_FALSE;
    }
    gl->v3dLocked = GL_TRUE;
    return GL_TRUE;
}

void MGLUnlockDisplay(GLcontext gl)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (nv->linear_locked) {
        resolveContext(nv);
        nv->linear_locked = FALSE;
        nv->tile_valid = FALSE;
    }
    if (gl->v3dLocked) {
        unlockDrawSurface(nv->drawable);
        gl->v3dLocked = GL_FALSE;
    }
}

GLboolean MGLLockBack(GLcontext gl, MGLLockInfo* info)
{
    if (!info) {
        return GL_FALSE;
    }
    *info = (MGLLockInfo){0};
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (!resolveContext(nv) || !MGLLockDisplay(gl)) {
        return GL_FALSE;
    }
    struct G84DrawTarget* target = windowDrawTarget(((struct NvidiaContext*)gl)->drawable);
    const struct RenderInfo* surface = target->surface;
    info->width = target->width;
    info->height = target->height;
    info->depth = surface->RGBFormat == RGBFB_R5G6B5PC ? 16 : 32;
    info->pixel_format = surface->RGBFormat == RGBFB_R5G6B5PC ? PIXFMT_RGB16PC : PIXFMT_BGRA32;
    info->pitch = surface->BytesPerRow;
    info->base_address = surface->Memory;
    nv->linear_locked = TRUE;
    return GL_TRUE;
}

void MGLLockMode(GLcontext gl, GLenum mode)
{
    if (mode == MGL_LOCK_MANUAL || mode == MGL_LOCK_AUTOMATIC || mode == MGL_LOCK_SMART) {
        gl->LockMode = mode;
    } else {
        GLFlagError(gl, 1, GL_INVALID_ENUM);
    }
}

void MGLEnableSync(GLcontext gl, GLboolean enable) { gl->DoSync = enable; }

void MGLSwitchDisplay(GLcontext gl)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    MGLUnlockDisplay(gl);
    if (!submitPendingTriangles(nv)) {
        return;
    }
    if (gl->DoSync && nv->owned_screen) {
        WaitTOF();
    }

    /* Only the private screen stays ours until the next swap or context close.
     * Windows must finish inside the Layers lock and bitmap callers can reuse
     * the pixels as soon as the swap returns. */
    BOOL deferWait = nv->owned_screen && gl->RequestedBuffers >= 2 && !gl->DoSync;
    if ((!drawableProvider(nv->drawable) && !resolveContext(nv)) ||
        !presentWindowDrawable(nv->drawable, deferWait)) {
        GLFlagError(gl, 1, GL_INVALID_OPERATION);
    } else {
        nv->dirty = FALSE;
    }
}

GLboolean MGLReadbackBegin(GLcontext gl, UBYTE** pixels, ULONG* pitch, APTR* scratch)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    *pixels = NULL;
    *pitch = 0;
    *scratch = NULL;

    struct RTGDrawable* provider = drawableProvider(nv->drawable);
    if (provider) {
        if (!submitPendingTriangles(nv)) {
            GLFlagError(gl, 1, GL_INVALID_OPERATION);
            return GL_FALSE;
        }

        LONG rc = readRTGDrawable(provider, pixels, pitch);
        if (rc != RTG3D_OK) {
            GLFlagError(gl, 1, rc == RTG3D_NO_MEMORY ? GL_OUT_OF_MEMORY : GL_INVALID_OPERATION);
            return GL_FALSE;
        }

        *scratch = *pixels;
        return GL_TRUE;
    }

    struct RenderInfo* surface = resolveContext(nv) ? lockDrawSurface(nv->drawable) : NULL;
    if (!surface) {
        return GL_FALSE;
    }
    if (surface->RGBFormat == RGBFB_B8G8R8A8) {
        *pixels = surface->Memory;
        *pitch = surface->BytesPerRow;
        return GL_TRUE;
    }
    /* MiniGL's CPU color packer consumes BGRA8, including for GL_FLOAT and
     * packed rows. Expand a 565 surface only for an application readback. */
    ULONG width = gl->backend.width, height = gl->backend.height;
    *pitch = width * 4;
    *pixels = *scratch = AllocVec(*pitch * height, MEMF_ANY);
    if (!*pixels) {
        GLFlagError(gl, 1, GL_OUT_OF_MEMORY);
        return GL_FALSE;
    }
    for (ULONG y = 0; y < height; ++y) {
        UBYTE* out = *pixels + y * *pitch;
        const UWORD* row = (const UWORD*)((const UBYTE*)surface->Memory + y * surface->BytesPerRow);
        for (ULONG x = 0; x < width; ++x) {
            UWORD value = __builtin_bswap16(row[x]);
            unsigned r = value >> 11, g = value >> 5 & 63, b = value & 31;
            *out++ = b << 3 | b >> 2;
            *out++ = g << 2 | g >> 4;
            *out++ = r << 3 | r >> 2;
            *out++ = 255;
        }
    }
    return GL_TRUE;
}

void MGLReadbackEnd(GLcontext gl, APTR scratch)
{
    FreeVec(scratch);
    unlockDrawSurface(((struct NvidiaContext*)gl)->drawable);
}
