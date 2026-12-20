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

static BOOL privatePixels(GLint width, GLint height, const struct Sample* samples, unsigned count)
{
    BOOL ok = TRUE;
    for (unsigned i = 0; i < count; ++i) {
        const struct Sample* sample = &samples[i];
        GLint x = ((2 * sample->x + 1) * width) / (2 * TEST_WIDTH);
        GLint y = ((2 * sample->y + 1) * height) / (2 * TEST_HEIGHT);
        GLubyte pixel[4] = {23, 23, 23, 23};
        glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        GLenum error = glGetError();
        BOOL color = (sample->red == 127 ? pixel[0] >= 123 && pixel[0] <= 132 : pixel[0] == sample->red) &&
            (sample->green == 128 ? pixel[1] >= 125 && pixel[1] <= 130 : pixel[1] == sample->green) &&
            pixel[2] == sample->blue;
        printf("Private pixel %s %u,%u,%u,%u GL %04x\n",
            sample->name, pixel[0], pixel[1], pixel[2], pixel[3], error);
        ok &= color && error == GL_NO_ERROR;
    }
    return ok;
}

static const struct Sample offsetSamples[] = {
    {"positive bias rejected", 20, 20, 255, 0, 0},
    {"negative bias accepted", 48, 20, 0, 255, 0},
    {"bias disabled", 76, 20, 255, 0, 0},
    {"outside geometry", 4, 4, 0, 0, 255}
};

static void offsetFrame(void)
{
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glColor4ub(255, 0, 0, 255);
    rectangle(8, 8, 88, 40, 0.0f);

    /* Equality passes on the left unless the positive bias is applied.
     * With LESS, only the negative bias can pass in the middle. */
    glColor4ub(0, 255, 0, 255);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0.0f, 16.0f);
    rectangle(8, 8, 32, 40, 0.0f);
    glDepthFunc(GL_LESS);
    glPolygonOffset(0.0f, -16.0f);
    rectangle(32, 8, 64, 40, 0.0f);
    glDisable(GL_POLYGON_OFFSET_FILL);
    rectangle(64, 8, 88, 40, 0.0f);
}

static const struct Sample alphaSamples[] = {
    {"discard leaves depth untouched", 20, 20, 0, 255, 0},
    {"modulated alpha accepted", 48, 20, 255, 0, 0},
    {"alpha test disabled", 76, 20, 255, 0, 0},
    {"outside geometry", 4, 4, 0, 0, 255}
};

static void alphaFrame(void)
{
    const GLubyte whiteHalf[] = {255, 255, 255, 128};
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, whiteHalf);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDisable(GL_BLEND);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    /* Each alpha is above 3/8, but the product is only about 1/4. */
    glColor4ub(255, 0, 0, 128);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.375f);
    rectangle(8, 8, 32, 40, 0.0f);
    glAlphaFunc(GL_GREATER, 0.125f);
    rectangle(32, 8, 64, 40, 0.0f);
    glAlphaFunc(GL_NEVER, 0.0f);
    glDisable(GL_ALPHA_TEST);
    rectangle(64, 8, 88, 40, 0.0f);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &texture);

    glColor4ub(0, 255, 0, 255);
    rectangle(8, 8, 88, 40, 0.5f);
}

static const struct Sample fogSamples[] = {
    {"linear fog", 20, 20, 127, 128, 0},
    {"exponential fog", 48, 20, 127, 128, 0},
    {"squared exponential fog", 76, 20, 127, 128, 0},
    {"outside geometry", 4, 4, 0, 0, 255}
};

static void fogFrame(void)
{
    GLfloat green[] = {0, 1, 0, 0};
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glColor4ub(255, 0, 0, 255);
    glFogfv(GL_FOG_COLOR, green);
    glEnable(GL_FOG);

    /* With W = 1, each mode should mix equal parts red and green.
     * The fog color's zero alpha must leave the incoming alpha intact. */
    glFogf(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 2);
    rectangle(8, 8, 32, 40, 0.0f);
    glFogf(GL_FOG_MODE, GL_EXP);
    glFogf(GL_FOG_DENSITY, 0.69314718f);
    rectangle(32, 8, 64, 40, 0.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glFogf(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, 0.83255461f);
    rectangle(64, 8, 88, 40, 0.0f);
    glDisable(GL_FOG);
    glDisable(GL_BLEND);
}

static const struct Sample environmentSamples[] = {
    {"add green to red", 20, 20, 255, 255, 0},
    {"blend toward blue environment", 48, 20, 255, 0, 0},
    {"half-alpha green decal", 76, 20, 127, 128, 0},
    {"outside geometry", 4, 4, 0, 0, 255}
};

static void environmentFrame(void)
{
    const GLubyte greenHalf[] = {0, 255, 0, 128};
    GLfloat blue[] = {0, 0, 1, 1};
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, greenHalf);
    glEnable(GL_TEXTURE_2D);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glColor4ub(255, 0, 0, 255);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
    rectangle(8, 8, 32, 40, 0.0f);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_BLEND);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, blue);
    glColor4ub(255, 255, 0, 255);
    rectangle(32, 8, 64, 40, 0.0f);
    glColor4ub(255, 0, 0, 255);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_DECAL);
    rectangle(64, 8, 88, 40, 0.0f);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &texture);
}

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
    BOOL before = privatePixels(width, height, firstSamples, sizeof(firstSamples) / sizeof(*firstSamples));
    BOOL first = frameResult(bitmap, firstSamples, sizeof(firstSamples) / sizeof(*firstSamples));
    blendedFrame(texture);
    before &= privatePixels(width, height, blendedSamples, sizeof(blendedSamples) / sizeof(*blendedSamples));
    BOOL second = frameResult(bitmap, blendedSamples, sizeof(blendedSamples) / sizeof(*blendedSamples));
    printf("Explicit mode textured/depth frame %s, blended frame %s\n",
        first ? "pass" : "FAIL", second ? "pass" : "FAIL");

    offsetFrame();
    unsigned count = sizeof(offsetSamples) / sizeof(*offsetSamples);
    before &= privatePixels(width, height, offsetSamples, count);
    BOOL offset = frameResult(bitmap, offsetSamples, count);
    printf("Polygon offset frame %s\n", offset ? "pass" : "FAIL");

    alphaFrame();
    count = sizeof(alphaSamples) / sizeof(*alphaSamples);
    before &= privatePixels(width, height, alphaSamples, count);
    BOOL alpha = frameResult(bitmap, alphaSamples, count);
    printf("Alpha test frame %s\n", alpha ? "pass" : "FAIL");
    fogFrame();
    count = sizeof(fogSamples) / sizeof(*fogSamples);
    before &= privatePixels(width, height, fogSamples, count);
    BOOL fog = frameResult(bitmap, fogSamples, count);
    printf("Fog frame %s\n", fog ? "pass" : "FAIL");
    environmentFrame();
    count = sizeof(environmentSamples) / sizeof(*environmentSamples);
    before &= privatePixels(width, height, environmentSamples, count);
    BOOL environment = frameResult(bitmap, environmentSamples, count);
    printf("Texture environment frame %s\n", environment ? "pass" : "FAIL");
    ok = before && first && second && offset && alpha && fog && environment;
    if (ok) {
        puts("PASS MiniGL RTG3D private readback before presentation");
    }
done:
    mglDeleteContext();
    return ok;
}

int main(int argc, char **argv)
{
    ULONG mode = 0;
    if (argc != 2 || !modeArg(argv[1], &mode)) {
        puts("Usage: MiniGLPrivatePixels <hexadecimal Picasso96 mode ID>");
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
