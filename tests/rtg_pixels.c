/* SPDX-License-Identifier: MPL-2.0 */
#include <exec/execbase.h>
#include <graphics/displayinfo.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/Picasso96.h>
#include <proto/rtg3d.h>
#include <proto/minigl.h>
#include <stdio.h>
#include <string.h>

#include "pixel_scene.h"

struct Library *P96Base, *RTG3DBase;
struct IntuitionBase* IntuitionBase;
struct GfxBase* GfxBase;

#include "pixel_check.h"

static int test(ULONG mode)
{
    struct Screen* screen = NULL;
    struct BitMap* bitmap = NULL;
    BOOL hasContext = FALSE;
    int rc = 20;
    RGBFTYPE format = p96GetModeIDAttr(mode, P96IDA_RGBFORMAT);
    if (!p96GetModeIDAttr(mode, P96IDA_ISP96) ||
        (format != RGBFB_R5G6B5PC && format != RGBFB_B8G8R8A8)) {
        puts("Select a Picasso96 RGB565PC or BGRA32 mode");
        goto done;
    }
    ULONG number = p96GetModeIDAttr(mode, P96IDA_BOARDNUMBER);
    const char* board = (const char*)p96GetModeIDAttr(mode, P96IDA_BOARDNAME);
    printf("Mode %08lx, board %lu (%s), P96 format %lu\n",mode,number,board ? board : "unnamed",(ULONG)format);
    screen = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Depth, p96GetModeIDAttr(mode, P96IDA_DEPTH),
        SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    if (!screen || (ULONG)GetVPModeID(&screen->ViewPort) != mode) {
        puts("Could not open the requested mode");
        goto done;
    }
    bitmap = screen->RastPort.BitMap;
    ULONG width = p96GetBitMapAttr(bitmap, P96BMA_WIDTH);
    ULONG height = p96GetBitMapAttr(bitmap, P96BMA_HEIGHT);
    ULONG nativeFormat = p96GetBitMapAttr(bitmap, P96BMA_RGBFORMAT);
    printf("Screen bitmap %lux%lu, format %lu\n", width, height, nativeFormat);
    if (nativeFormat != format || width < TEST_WIDTH || height < TEST_HEIGHT ||
        width > 32767 || height > 32767) {
        puts("Selected screen bitmap cannot hold the test viewport");
        goto done;
    }
    struct RTG3DOpenInfo open = {sizeof(open),RTG3D_ABI_VERSION,bitmap,mode,width,height};
    struct RTG3DBinding binding = {.size=sizeof(binding),.abiVersion=RTG3D_ABI_VERSION};
    LONG status = RTG3DOpen(&open,&binding);
    if (status != RTG3D_OK) {
        printf("Selected board has no usable RTG3D provider (open status %ld)\n",status);
        goto done;
    }
    struct RTG3DCaps caps = {.size=sizeof(caps)};
    status = binding.operations->getCaps(binding.context,&caps);
    RTG3DClose(&binding);
    if (status || !caps.maxTextureUnits || !caps.maxColorAttachments || caps.maxVertexAttributes < 3) {
        printf("Provider cannot run the textured shader (caps status %ld)\n",status);
        goto done;
    }
    BOOL depth = !!(caps.features & RTG3D_CAP_DEPTH_STENCIL);
    printf("Depth comparison %s; texture and blend enabled\n",depth?"enabled":"skipped (capability absent)");
    mglChooseNumberOfBuffers(2);
    hasContext = mglCreateContextFromBitMap(bitmap) != NULL;
    const char* renderer = hasContext ? (const char*)glGetString(GL_RENDERER) : NULL;
    printf("MiniGL renderer %s\n",renderer ? renderer : "unavailable");
    if (!renderer || strcmp(renderer,"Picasso96 RTG3D")) goto done;
    GLuint texture = texturedFrame(depth, width, height);
    BOOL first = frameResult(bitmap,firstSamples,sizeof(firstSamples)/sizeof(*firstSamples));
    blendedFrame(texture);
    BOOL second = frameResult(bitmap,blendedSamples,sizeof(blendedSamples)/sizeof(*blendedSamples));
    printf("Textured/depth frame %s, blended frame %s\n",first?"pass":"FAIL",second?"pass":"FAIL");
    rc = first && second ? 0 : 20;
done:
    if (hasContext) mglDeleteContext();
    if (screen) CloseScreen(screen);
    return rc;
}

int main(int argc, char** argv)
{
    ULONG mode = 0;
    BOOL list = argc == 2 && !strcmp(argv[1], "LIST");
    if (argc != 2 || (!list && !modeArg(argv[1], &mode))) {
        puts("Usage: MiniGLRTGPixels LIST | <hexadecimal Picasso96 mode ID>");
        return 20;
    }
    GfxBase=(APTR)OpenLibrary("graphics.library",39);
    P96Base=OpenLibrary("Picasso96API.library",2);
    int rc=20;
    if (list && GfxBase && P96Base) {
        ULONG id=INVALID_ID;
        unsigned found=0;
        while ((id=NextDisplayInfo(id))!=(ULONG)INVALID_ID) {
            if (!p96GetModeIDAttr(id,P96IDA_ISP96)) continue;
            ULONG fmt=p96GetModeIDAttr(id,P96IDA_RGBFORMAT);
            if (fmt!=RGBFB_R5G6B5PC && fmt!=RGBFB_B8G8R8A8) continue;
            const char* name=(const char*)p96GetModeIDAttr(id,P96IDA_BOARDNAME);
            printf("%08lx board %lu %s %lux%lu %s\n",id,p96GetModeIDAttr(id,P96IDA_BOARDNUMBER),
                name?name:"unnamed",p96GetModeIDAttr(id,P96IDA_WIDTH),p96GetModeIDAttr(id,P96IDA_HEIGHT),
                fmt==RGBFB_R5G6B5PC?"RGB565PC":"BGRA32");
            ++found;
        }
        rc=found?0:20;
    } else if (!list) {
        IntuitionBase=(APTR)OpenLibrary("intuition.library",39);
        RTG3DBase=OpenLibrary("rtg3d.library",1);
        if (GfxBase && IntuitionBase && P96Base && RTG3DBase && MiniGLOpen()) {
            rc=test(mode);
            MiniGLClose();
        } else {
            puts("Missing graphics.library, intuition.library, Picasso96API.library, rtg3d.library or minigl.library V29");
        }
    }
    if (RTG3DBase) CloseLibrary(RTG3DBase);
    if (P96Base) CloseLibrary(P96Base);
    if (IntuitionBase) CloseLibrary((APTR)IntuitionBase);
    if (GfxBase) CloseLibrary((APTR)GfxBase);
    return rc;
}
