/* Derived from MiniGL by Hyperion (1999–2002) and Dennis van der Boon
 * (2025–2026). The Hyperion MiniGL Open Source License applies; see LICENSE. */
#include "context.h"

void GLScissor(GLcontext context, GLint x, GLint y, GLsizei width, GLsizei height)
{

	if (width < 0 || height < 0)
	{
		GLFlagError(context, 1, GL_INVALID_VALUE);
		return;
	}

	context->ScissorBox[0] = x;
	context->ScissorBox[1] = y;
	context->ScissorBox[2] = (GLint)width;
	context->ScissorBox[3] = (GLint)height;

}

static GLclampf ctx_ClampUnit(GLclampf v)
{
	if (v < 0.0f) return 0.0f;
	if (v > 1.0f) return 1.0f;
	return v;
}

void GLClearColor(GLcontext context, GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha)
{
	red   = ctx_ClampUnit(red);
	green = ctx_ClampUnit(green);
	blue  = ctx_ClampUnit(blue);
	alpha = ctx_ClampUnit(alpha);

	red *= 255.0;
	green *= 255.0;
	blue *= 255.0;
	alpha *= 255.0;

	context->ClearColor = ((GLubyte)(alpha)<<24)
						+ ((GLubyte)(red)<<16)
						+ ((GLubyte)(green)<<8)
						+ ((GLubyte)(blue));
}

void GLDepthMask(GLcontext context, GLboolean flag)
{

	context->DepthMask = flag;
}

void GLDepthFunc(GLcontext context, GLenum func)
{
	v3d_u32 zmode = V3D_Z_LESS;

	switch(func)
	{
		case GL_NEVER:      zmode = V3D_Z_NEVER; break;
		case GL_LESS:       zmode = V3D_Z_LESS; break;
		case GL_EQUAL:      zmode = V3D_Z_EQUAL; break;
		case GL_LEQUAL:     zmode = V3D_Z_LEQUAL; break;
		case GL_GREATER:    zmode = V3D_Z_GREATER; break;
		case GL_NOTEQUAL:   zmode = V3D_Z_NOTEQUAL; break;
		case GL_GEQUAL:     zmode = V3D_Z_GEQUAL; break;
		case GL_ALWAYS:     zmode = V3D_Z_ALWAYS; break;
		default:

			GLFlagError(context, 1, GL_INVALID_ENUM);
			return;
	}
	context->backend.zmode = zmode;

}

void GLClearDepth(GLcontext context, GLclampd depth)
{
	context->ClearDepth = (double)depth;
}

void MGLMinTriArea(GLcontext context, GLfloat area)
{
	context->MinTriArea = area;
}

void MGLSetState(GLcontext context, const GLenum cap, const GLboolean flag)
{
	int active = context->ActiveTexture;

	switch(cap)
	{
		case GL_ALPHA_TEST:
			context->AlphaTest_State = flag;
			context->backend.alpha_test_enable = flag;
		break;
		case GL_BLEND:
			context->Blend_State = flag;
		break;
		case GL_TEXTURE_2D:
			context->Texture2D_State[active] = flag;
		break;
		case GL_TEXTURE_GEN_S:
			context->TextureGenS_State = flag;
			break;
		case GL_TEXTURE_GEN_T:
			context->TextureGenT_State = flag;
			break;
		case GL_FOG:

			context->FogDirty = GL_TRUE;
			context->Fog_State = flag;
			break;
		case GL_SCISSOR_TEST:
			context->Scissor_State = flag;
			context->backend.scissor_enable = flag;
			break;
		case GL_CULL_FACE:
			context->CullFace_State = flag;
			break;
		case GL_DEPTH_WRITEMASK:

			context->DepthMask = flag ;
		break ;
		case GL_DEPTH_TEST:
			context->DepthTest_State = flag;

			break;
		case GL_DITHER:
			context->Dither_State = flag;
			break;
		case GL_POINT_SMOOTH:
			context->PointSmooth_State = flag;
			break;
		case MGL_PERSPECTIVE_MAPPING:

			context->PerspectiveMapping_State = flag;
			break;
		case MGL_Z_OFFSET:

			context->ZOffset_State = flag;
			break;
		case GL_POLYGON_OFFSET_FILL:
			context->PolygonOffsetFill_State = flag;
			break;
		case MGL_ARRAY_TRANSFORMATIONS:
			context->VertexArrayPipeline = flag;
			break;

		case GL_POLYGON_OFFSET_LINE:
			context->PolygonOffsetLine_State = flag;
			break;
		case GL_POLYGON_OFFSET_POINT:
			context->PolygonOffsetPoint_State = flag;
			break;
		case GL_SHARED_TEXTURE_PALETTE_EXT:
			context->SharedTexturePalette_State = flag;
			break;

		case GL_LIGHTING:

			if (context->Lighting_State == flag)
				break;

			context->Lighting_State = flag;
			context->LightSerial++;
			light_Fold(context);
			break;

		case GL_COLOR_MATERIAL:

			if (context->ColorMaterial_State == flag)
				break;

			context->ColorMaterial_State = flag;
			context->LightSerial++;
			light_Fold(context);
			break;

		case GL_LIGHT0: case GL_LIGHT1: case GL_LIGHT2: case GL_LIGHT3:
		case GL_LIGHT4: case GL_LIGHT5: case GL_LIGHT6: case GL_LIGHT7:
		{
			GLuint bit  = 1U << (cap - GL_LIGHT0);
			GLuint want = flag ? bit : 0u;

			if ((context->LightMask & bit) == want)
				break;

			context->LightMask = flag ? (context->LightMask | bit)
			                          : (context->LightMask & ~bit);

			context->LightSerial++;
			light_Fold(context);
			break;
		}

		default:

			GLFlagError(context, 1, GL_INVALID_ENUM);
			break;
	}
}

const GLubyte* nvidiaGetString(GLcontext context, GLenum name)
{
    switch (name) {
    case GL_RENDERER:
        return (const GLubyte*)drawableName(((struct NvidiaContext*)context)->drawable);
    case GL_VENDOR:
        return (const GLubyte*)"AmigaPorts";
    case GL_VERSION:
        return (const GLubyte*)"1.1 MiniGL";
    case GL_EXTENSIONS:
        return (const GLubyte*)"GL_MGL_ARB_multitexture GL_EXT_compiled_vertex_array GL_ARB_multitexture";
    default:
        GLFlagError(context, 1, GL_INVALID_ENUM);
        return NULL;
    }
}
