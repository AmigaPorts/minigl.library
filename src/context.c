/* Derived from Hyperion's MiniGL context defaults (1999–2002) and
 * Dennis van der Boon's MiniGL frontend (2025–2026).
 * The Hyperion MiniGL Open Source License applies; see LICENSE. */
#include "context.h"

#include <exec/memory.h>
#include <proto/exec.h>

#define DEFAULT_OPTIONS { .vertex_count = 1024, .texture_count = 4096, .multitex_count = 4096, \
    .buffers = 1, .pixel_depth = 24, .depth_bits = 32, .no_mipmaps = GL_TRUE }

struct ContextOptions contextOptions = DEFAULT_OPTIONS;

void resetContextOptions(void)
{
    contextOptions = (struct ContextOptions)DEFAULT_OPTIONS;
}

void mglChooseVertexBufferSize(int size)
{
    if (size > 0) {
        contextOptions.vertex_count = size;
    }
}

void mglChooseTextureBufferSize(int size)
{
    if (size > 0 && size <= 1048576) {
        contextOptions.texture_count = size;
    }
}

void mglChooseMtexBufferSize(int size)
{
    if (size >= 0 && size <= 0x7ffffffc) {
        contextOptions.multitex_count = (size + 3) & ~3;
    }
}

void mglChooseNumberOfBuffers(int number) { contextOptions.buffers = number; }
void mglChoosePixelDepth(int depth) { contextOptions.pixel_depth = depth; }
void mglChooseZBufferDepth(int bits) { contextOptions.depth_bits = bits == 16 ? 16 : 32; }
void mglChooseWindowMode(GLboolean flag) { contextOptions.window = flag; }
void mglChooseGuardBand(GLboolean flag) { contextOptions.guard_band = flag; }
void mglProposeCloseDesktop(GLboolean flag) { contextOptions.close_desktop = flag; }
void mglProhibitMipMapping(GLboolean flag) { contextOptions.no_mipmaps = flag; }
void mglProhibitAlphaFallback(GLboolean flag) { contextOptions.no_alpha_fallback = flag; }

extern void GLMatrixInit(GLcontext context);

void initContextState(GLcontext context)
{
    context->CurrentPrimitive = GL_BASE;
    context->NormalBuffer[0].z = 1.0f;
    context->CurrentTexQ = context->CurTexQ0 = 1.0f;
    context->PackAlign = context->UnpackAlign = 4;
    context->Dither_State = GL_TRUE;
    context->ColorMaskR = context->ColorMaskG = context->ColorMaskB = context->ColorMaskA = GL_TRUE;
    context->FogStart = 1.0;
    context->FogRange = 1.0;
    context->backend.fog_start = 1.0f;
    context->backend.fog_end = 0.1f;
    context->backend.fog_density = 1.0f;
    light_SetDefaults(context);

    for (unsigned unit = 0; unit < MAX_TEXUNIT; ++unit) {
        context->TexEnv[unit] = GL_MODULATE;
    }
    context->RequestedBuffers = contextOptions.buffers;
    context->PerspectiveMapping_State = GL_TRUE;
    context->CurrentCullFace = GL_BACK;
    context->CurrentFrontFace = GL_CCW;
    context->CurrentCullSign = 1;
    context->CurrentColor = (MGLColor){ .r = 1, .g = 1, .b = 1, .a = 1 };
    context->UpdateCurrentColor = GL_TRUE;
    context->ShadeModel = context->CurShadeModel = GL_SMOOTH;
    context->DepthMask = GL_TRUE;
    context->ClearDepth = 1.0;
    context->backend.zmode = V3D_Z_LESS;
    context->backend.alpha_func = V3D_ALPHAFUNC_ALWAYS;
    context->LockMode = MGL_LOCK_MANUAL;
    context->NoMipMapping = contextOptions.no_mipmaps;
    context->NoFallbackAlpha = contextOptions.no_alpha_fallback;
    context->SrcAlpha = context->CurBlendSrc = GL_ONE;
    context->DstAlpha = context->CurBlendDst = GL_ZERO;
    /* Both the public blend factors and the dispatch context encode ONE as 1.
     * The zero-initialized destination factors and ADD equations are already set. */
    context->backend.blend_srcmode = context->backend.blend_alpha_srcmode = GL_ONE;

    context->CurPolygonMode = context->CurPolygonModeBack = GL_FILL;
    context->VertexArrayPipeline = GL_TRUE;
    context->ArrayPointer.colors = (UBYTE*)&context->VertexBuffer[0].color;
    context->ArrayPointer.colorstride = sizeof(MGLVertex);
    context->ArrayPointer.colormode = MGLA_COLOR_FLOAT_RGBA;
    context->ArrayPointer.texcoords = (UBYTE*)&context->VertexBuffer[0].v.u0;
    context->ArrayPointer.texcoordstride = sizeof(MGLVertex);
    context->ArrayPointer.texcoordsize = 2;
    context->ArrayPointer.verts = (UBYTE*)&context->VertexBuffer[0].v.x;
    context->ArrayPointer.vertexstride = sizeof(MGLVertex);
    context->ArrayPointer.vertexsize = 3;

    context->MinTriArea = 0.5f;
    context->CurrentPointSize = context->CurrentLineWidth = 1.0f;
    context->TexGenModeS = context->TexGenModeT = GL_EYE_LINEAR;
    context->ObjectPlaneS[0] = context->EyePlaneS[0] = 1.0f;
    context->ObjectPlaneT[1] = context->EyePlaneT[1] = 1.0f;
    context->CurrentIndex = 1.0f;
    context->CurrentEdgeFlag = GL_TRUE;
    context->ReadBufferMode = context->DrawBufferMode = GL_FRONT;
    context->IndexArrayType = context->NormalArrayType = GL_FLOAT;
    context->NormalArrayStep = 3 * sizeof(GLfloat);
    context->ObjectPlaneS[0] = context->EyePlaneS[0] = 1.0f;
    context->ObjectPlaneT[1] = context->EyePlaneT[1] = 1.0f;
    context->ClipFlags = MGL_CLIP_NEGW | MGL_CLIP_FRONT | MGL_CLIP_BACK | MGL_CLIP_RIGHT | MGL_CLIP_LEFT |
        MGL_CLIP_BOTTOM | MGL_CLIP_TOP;
    context->GuardBand = contextOptions.guard_band;
    GLMatrixInit(context);
}

struct Library* UtilityBase;
struct Library* CyberGfxBase;
struct IntuitionBase* IntuitionBase;
struct GfxBase* GfxBase;
extern struct Library* P96Base;
extern void Init_ArrayToElements_Warpper(void);

GLboolean MGLInit(void)
{
    if (P96Base) {
        return GL_TRUE;
    }

    GfxBase = (struct GfxBase*)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase*)OpenLibrary("intuition.library", 39);
    UtilityBase = OpenLibrary("utility.library", 37);
    CyberGfxBase = OpenLibrary("cybergraphics.library", 0);
    P96Base = OpenLibrary("Picasso96API.library", 2);

    if (!GfxBase || !IntuitionBase || !UtilityBase || !CyberGfxBase || !P96Base) {
        MGLTerm();
        return GL_FALSE;
    }

    resetContextOptions();
    Init_ArrayToElements_Warpper();
    return GL_TRUE;
}

void MGLTerm(void)
{
    if (P96Base) {
        CloseLibrary(P96Base);
        P96Base = NULL;
    }
    if (CyberGfxBase) {
        CloseLibrary(CyberGfxBase);
        CyberGfxBase = NULL;
    }
    if (UtilityBase) {
        CloseLibrary(UtilityBase);
        UtilityBase = NULL;
    }
    if (IntuitionBase) {
        CloseLibrary((struct Library*)IntuitionBase);
        IntuitionBase = NULL;
    }
    if (GfxBase) {
        CloseLibrary((struct Library*)GfxBase);
        GfxBase = NULL;
    }
}
