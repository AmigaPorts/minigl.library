/* SPDX-License-Identifier: MPL-2.0 */
#include <graphics/displayinfo.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/Picasso96.h>
#include <proto/minigl.h>
#include <stdio.h>
#include <string.h>

#include "pixel_scene.h"

struct Library *P96Base;
struct GfxBase *GfxBase;

#include "pixel_check.h"

static BOOL testMode(ULONG mode)
{
    if (!p96GetModeIDAttr(mode, P96IDA_ISP96)) {
        puts("Selected mode does not belong to Picasso96");
        return FALSE;
    }

    RGBFTYPE format = p96GetModeIDAttr(mode, P96IDA_RGBFORMAT);
    if (format != RGBFB_R5G6B5PC && format != RGBFB_B8G8R8A8) {
        puts("Select a Picasso96 RGB565PC or BGRA32 mode");
        return FALSE;
    }

    const char *name = (const char *)p96GetModeIDAttr(mode, P96IDA_BOARDNAME);
    ULONG number = p96GetModeIDAttr(mode, P96IDA_BOARDNUMBER);
    printf("Requested mode %08lx, board %lu (%s), P96 format %lu\n",
        mode, number, name ? name : "unnamed", (ULONG)format);

    GLint width = 0, height = 0;
    mglChooseNumberOfBuffers(2);
    if (!mglCreateContextFromID(mode, &width, &height)) {
        puts("MiniGL could not create the requested fullscreen context");
        return FALSE;
    }

    BOOL ok = FALSE;
    struct Window *window = mglGetInputWindowHandle();
    if (!window || window != mglGetWindowHandle() || !window->WScreen ||
        (window->Flags & (WFLG_BORDERLESS | WFLG_BACKDROP)) != (WFLG_BORDERLESS | WFLG_BACKDROP)) {
        puts("MiniGL did not return its fullscreen input window");
        goto done;
    }
    struct Screen *screen = window->WScreen;
    ULONG selected = GetVPModeID(&screen->ViewPort);
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    printf("Opened mode %08lx, MiniGL renderer %s, viewport %ldx%ld\n",
        selected, renderer ? renderer : "unavailable", (LONG)width, (LONG)height);
    if (selected != mode || !renderer || strcmp(renderer, "Picasso96 RTG3D")) {
        goto done;
    }

    struct BitMap *bitmap = screen->RastPort.BitMap;
    if (!bitmap || width < TEST_WIDTH || height < TEST_HEIGHT ||
        (ULONG)width != p96GetBitMapAttr(bitmap, P96BMA_WIDTH) ||
        (ULONG)height != p96GetBitMapAttr(bitmap, P96BMA_HEIGHT) ||
        p96GetBitMapAttr(bitmap, P96BMA_RGBFORMAT) != format) {
        puts("The selected screen bitmap and viewport do not match");
        goto done;
    }

    /* Both qualification boards supply depth. Requiring the depth-rejected
     * fragment makes loss of that feature an observable pixel failure. */
    GLuint texture = texturedFrame(TRUE, width, height);
    BOOL first = frameResult(bitmap, firstSamples, sizeof(firstSamples) / sizeof(*firstSamples));
    blendedFrame(texture);
    BOOL second = frameResult(bitmap, blendedSamples, sizeof(blendedSamples) / sizeof(*blendedSamples));
    printf("Explicit mode textured/depth frame %s, blended frame %s\n",
        first ? "pass" : "FAIL", second ? "pass" : "FAIL");
    ok = first && second;
done:
    mglDeleteContext();
    return ok;
}

int main(int argc, char **argv)
{
    ULONG mode = 0;
    if (argc != 2 || !modeArg(argv[1], &mode)) {
        puts("Usage: MiniGLModePixels <hexadecimal Picasso96 mode ID>");
        return 20;
    }

    GfxBase = (APTR)OpenLibrary("graphics.library", 39);
    P96Base = OpenLibrary("Picasso96API.library", 2);
    BOOL ok = FALSE;
    if (GfxBase && P96Base && MiniGLOpen()) {
        ok = testMode(mode);
        MiniGLClose();
    } else {
        puts("Could not open graphics.library, Picasso96API.library and minigl.library V29");
    }
    if (P96Base) CloseLibrary(P96Base);
    if (GfxBase) CloseLibrary((APTR)GfxBase);
    return ok ? 0 : 20;
}
