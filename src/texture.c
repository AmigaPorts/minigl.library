/* Texture state and pixel transfer adapted from MiniGL.
 * Copyright 1999–2002 Hyperion, 2025–2026 Dennis van der Boon.
 * The Hyperion MiniGL Open Source License applies; see LICENSE. */
#include "context.h"
#include "rtg_drawable.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct TextureLevel {
    void* allocation;
    UBYTE* data;
    UWORD width, height;
    ULONG pitch;
    BOOL opaque, alphaOnly, luminance;
};

struct Texture {
    V3DTexture state;
    struct RTGImage* providerImage;
    BOOL providerComplete;
    struct TextureLevel levels[13];
};

static int tex_NameInRange(GLcontext context, GLuint texture)
{
	if (texture == 0)
		return 0;
	if (context->textureObjects == NULL || context->GeneratedTextures == NULL)
		return 0;

	return (texture < (GLuint)context->textureObjectCount);
}

GLboolean GLIsTexture(GLcontext context, GLuint texture)
{
	if (!tex_NameInRange(context, texture))
		return GL_FALSE;

	return context->GeneratedTextures[texture] ? GL_TRUE : GL_FALSE;
}

GLboolean GLAreTexturesResident(GLcontext context, GLsizei n, const GLuint *textures, GLboolean *residences)
{
	GLsizei i;

	if (context->CurrentPrimitive != GL_BASE)
	{
		GLFlagError(context, 1, GL_INVALID_OPERATION);
		return GL_FALSE;
	}

	if (n < 0)
	{
		GLFlagError(context, 1, GL_INVALID_VALUE);
		return GL_FALSE;
	}

	if (n > 0 && textures == NULL)
		return GL_FALSE;

	for (i = 0; i < n; i++)
	{
		if (!GLIsTexture(context, textures[i]))
		{
			GLFlagError(context, 1, GL_INVALID_VALUE);
			return GL_FALSE;
		}
	}

	return GL_TRUE;
}

void GLGenTextures(GLcontext context, GLsizei n, GLuint *textures)
{
	int i,j;

	GLFlagError(context, n < 0, GL_INVALID_VALUE);

	if (n < 0 || textures == NULL)
		return;

	j = 1;
	for (i=0; i<n; i++)
	{

		while (j < context->textureObjectCount)
		{
			if (context->GeneratedTextures[j] == 0) break;
			j++;
		}

		if (j >= context->textureObjectCount)
		{
		    GLFlagError(context, 1, GL_OUT_OF_MEMORY);
		    while (i < n) { *textures++ = 0; i++; }
		    return;
		}

		*textures = j;
		context->GeneratedTextures[j] = 1;
		textures++;
		j++;
	}
}

void tex_SetEnv(GLcontext context, GLenum env)
{
	V3DTexture *tex;

	if (context->ActiveTexture)
		tex = context->textureObjects[context->VirtualBinding];
	else
		tex = context->textureObjects[context->CurrentBinding];

	(void)tex;

	context->CurTexEnv = env;

	switch(env)
	{
		case GL_MODULATE:
		case GL_DECAL:
		case GL_REPLACE:
		case GL_BLEND:
		case GL_ADD:
			context->TexEnv[context->ActiveTexture ? 1 : 0] = env;
			break;
		default:
			break;
	}
}

void GLTexEnvfv(GLcontext context, GLenum target, GLenum pname, const GLfloat *params)
{
	int unit = context->ActiveTexture ? 1 : 0;
	int i;

	if (target != GL_TEXTURE_ENV || params == NULL)
	{
		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}

	if (pname == GL_TEXTURE_ENV_MODE)
	{
		GLTexEnvi(context, target, pname, (GLint)params[0]);
		return;
	}

	if (pname != GL_TEXTURE_ENV_COLOR)
	{
		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}

	for (i = 0; i < 4; i++)
	{
		GLfloat v = params[i];

		if (v < 0.0f) v = 0.0f;
		if (v > 1.0f) v = 1.0f;
		context->TexEnvColor[unit][i] = v;
	}
}

static UBYTE tex_GLFilter2V3D(GLenum filter)
{
	switch(filter)
	{
		case GL_NEAREST:                return V3D_TEXFILTER_NEAREST;
		case GL_LINEAR:                 return V3D_TEXFILTER_LINEAR;
		case GL_NEAREST_MIPMAP_NEAREST: return V3D_TEXFILTER_NEAREST_MIPMAP;
		case GL_LINEAR_MIPMAP_NEAREST:  return V3D_TEXFILTER_LINEAR_MIPMAP;
		case GL_NEAREST_MIPMAP_LINEAR:  return V3D_TEXFILTER_NEAREST_MIPMAP;
		case GL_LINEAR_MIPMAP_LINEAR:   return V3D_TEXFILTER_LINEAR_MIPMAP;
	}
	return V3D_TEXFILTER_NEAREST;
}

static UBYTE tex_GLMipFilterNearest(GLenum min_filter)
{
	switch(min_filter)
	{
		case GL_NEAREST_MIPMAP_NEAREST: return 1;
		case GL_LINEAR_MIPMAP_NEAREST:  return 1;
		case GL_NEAREST_MIPMAP_LINEAR:  return 0;
		case GL_LINEAR_MIPMAP_LINEAR:   return 0;
	}

	return 1;
}

static V3DTexture *tex_Bound(GLcontext context)
{
	if (context->ActiveTexture)
		return context->textureObjects[context->VirtualBinding];

	return context->textureObjects[context->CurrentBinding];
}

void tex_SetMinFilter(GLcontext context, GLenum min)
{
	V3DTexture *tex = tex_Bound(context);

	if (!tex) return;

	tex->min_filter = tex_GLFilter2V3D(min);
	tex->mip_filter_nearest = tex_GLMipFilterNearest(min);
}

void tex_SetMagFilter(GLcontext context, GLenum mag)
{
	V3DTexture *tex = tex_Bound(context);

	if (!tex) return;

	tex->mag_filter = tex_GLFilter2V3D(mag);
}

void tex_SetWrapS(GLcontext context, GLenum wrap_s)
{
	V3DTexture *tex = tex_Bound(context);

	if (!tex) return;

	tex->wrap_s = (wrap_s == GL_REPEAT) ? V3D_TEXWRAP_REPEAT : V3D_TEXWRAP_CLAMP;
}

void tex_SetWrapT(GLcontext context, GLenum wrap_t)
{
	V3DTexture *tex = tex_Bound(context);

	if (!tex) return;

	tex->wrap_t = (wrap_t == GL_REPEAT) ? V3D_TEXWRAP_REPEAT : V3D_TEXWRAP_CLAMP;
}

void GLTexParameteri(GLcontext context, GLenum target, GLenum pname, GLint param)
{
	switch(pname)
	{

		case GL_TEXTURE_MIN_FILTER:
			tex_SetMinFilter(context, (GLenum)param);
			break;

		case GL_TEXTURE_MAG_FILTER:
			tex_SetMagFilter(context, (GLenum)param);
			break;

		case GL_TEXTURE_WRAP_S:
			tex_SetWrapS(context, (GLenum)param);
			break;

		case GL_TEXTURE_WRAP_T:
			tex_SetWrapT(context, (GLenum)param);
			break;
		default:
			GLFlagError(context, 1, GL_INVALID_ENUM);
	}
}

void GLPixelStorei(GLcontext context, GLenum pname, GLint param)
{
	switch(pname)
	{
		case GL_PACK_ALIGNMENT:
		case GL_UNPACK_ALIGNMENT:
			if (param != 1 && param != 2 && param != 4 && param != 8)
			{
				GLFlagError(context, 1, GL_INVALID_VALUE);
				return;
			}
			if (pname == GL_PACK_ALIGNMENT) context->PackAlign   = param;
			else                            context->UnpackAlign = param;
			break;

		case GL_UNPACK_ROW_LENGTH:
		case GL_UNPACK_SKIP_PIXELS:
		case GL_UNPACK_SKIP_ROWS:
			if (param < 0)
			{
				GLFlagError(context, 1, GL_INVALID_VALUE);
				return;
			}
			if      (pname == GL_UNPACK_ROW_LENGTH)  context->CurUnpackRowLength  = param;
			else if (pname == GL_UNPACK_SKIP_PIXELS) context->CurUnpackSkipPixels = param;
			else                                     context->CurUnpackSkipRows   = param;
			break;

		case GL_PACK_ROW_LENGTH:
		case GL_PACK_SKIP_PIXELS:
		case GL_PACK_SKIP_ROWS:
			if (param < 0)
			{
				GLFlagError(context, 1, GL_INVALID_VALUE);
				return;
			}
			if      (pname == GL_PACK_ROW_LENGTH)  context->PackRowLength  = param;
			else if (pname == GL_PACK_SKIP_PIXELS) context->PackSkipPixels = param;
			else                                   context->PackSkipRows   = param;
			break;

		case GL_PACK_SWAP_BYTES:
			context->PackSwapBytes = (param != 0) ? GL_TRUE : GL_FALSE;
			break;
		case GL_PACK_LSB_FIRST:
			context->PackLsbFirst  = (param != 0) ? GL_TRUE : GL_FALSE;
			break;

		default:
			break;
	}
}

static V3DTexture *tex_NewObject(GLcontext context, GLuint name)
{
	V3DTexture *tex = (V3DTexture *)calloc(1, sizeof(struct Texture));

	if (!tex)
		return NULL;

	memset(tex, 0, sizeof(V3DTexture));
	tex->min_filter         = tex_GLFilter2V3D(GL_NEAREST);
	tex->mag_filter         = tex_GLFilter2V3D(GL_LINEAR);
	tex->mip_filter_nearest = tex_GLMipFilterNearest(GL_NEAREST);
	tex->wrap_s             = V3D_TEXWRAP_REPEAT;
	tex->wrap_t             = V3D_TEXWRAP_REPEAT;
	tex->texenv_mode        = V3D_TEXENV_MODULATE;

	context->textureObjects[name] = tex;
	return tex;
}

void GLBindTexture(GLcontext context, GLenum target, GLuint texture)
{
   int active;

	if (target != GL_TEXTURE_2D) { GLFlagError(context, 1, GL_INVALID_ENUM); return; }

	if (texture != 0 && !tex_NameInRange(context, texture))
	{
		GLFlagError(context, 1, GL_INVALID_VALUE);
		return;
	}
	if (context->textureObjects == NULL)
		return;

	if (texture != 0 && context->textureObjects[texture] == NULL)
		(void)tex_NewObject(context, texture);

   active = context->ActiveTexture;

   if(active)
   {
	context->VirtualBinding = texture;

	context->backend.bound_texture[1] = context->textureObjects[context->VirtualBinding];

   }
   else
   {
	context->CurrentBinding = texture;

	context->backend.bound_texture[0] = context->textureObjects[context->CurrentBinding];

   }
}

static void releaseLevel(struct NvidiaContext* nv, struct TextureLevel* image)
{
    if (image->allocation) {
        if (nv->pending_count && (nv->pending_state.textures[0].rgba == image->data ||
            nv->pending_state.textures[1].rgba == image->data)) {
            submitPendingTriangles(nv);
        }

        nv->texture_bytes -= image->pitch * image->height + 255;
        freeDrawableMemory(nv->drawable, image->allocation);
        *image = (struct TextureLevel){0};
    }
}

static void releaseTexture(GLcontext gl, GLuint name)
{
    struct Texture* texture = (struct Texture*)gl->textureObjects[name];
    if (texture) {
        releaseRTGImage(drawableProvider(((struct NvidiaContext*)gl)->drawable), texture->providerImage);
        for (unsigned i = 0; i < 13; ++i) {
            releaseLevel((struct NvidiaContext*)gl, &texture->levels[i]);
        }
        free(texture);
        gl->textureObjects[name] = NULL;
    }
}

void freeContextTextures(GLcontext gl)
{
    if (gl->textureObjects) {
        for (int i = 0; i < gl->textureObjectCount; ++i) {
            releaseTexture(gl, i);
        }
    }
}

void GLDeleteTextures(GLcontext gl, GLsizei count, const GLuint* names)
{
    if (count < 0 || gl->CurrentPrimitive != GL_BASE) {
        GLFlagError(gl, 1, count < 0 ? GL_INVALID_VALUE : GL_INVALID_OPERATION);
        return;
    }
    for (int i = 0; i < count; ++i) {
        GLuint name = names[i];
        if (!tex_NameInRange(gl, name)) {
            continue;
        }
        if ((GLuint)gl->CurrentBinding == name) {
            gl->CurrentBinding = 0;
            gl->backend.bound_texture[0] = gl->textureObjects[0];
        }
        if ((GLuint)gl->VirtualBinding == name) {
            gl->VirtualBinding = 0;
            gl->backend.bound_texture[1] = gl->textureObjects[0];
        }
        releaseTexture(gl, name);
        gl->GeneratedTextures[name] = 0;
    }
}

void MGLTexMemStat(GLcontext gl, GLint* current, GLint* peak)
{
    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (current) {
        *current = nv->texture_bytes;
    }
    if (peak) {
        *peak = nv->texture_peak;
    }
}

static unsigned pixelBytes(GLenum format, GLenum type)
{
    if (type == MGL_UNSIGNED_SHORT_5_6_5 || type == 0x8363 || type == MGL_UNSIGNED_SHORT_4_4_4_4 || type == 0x8033) {
        return 2;
    }
    if (type != GL_UNSIGNED_BYTE) {
        return 0;
    }
    switch (format) {
    case 1: case GL_LUMINANCE: case GL_ALPHA: case GL_COLOR_INDEX: return 1;
    case 2: case GL_LUMINANCE_ALPHA: return 2;
    case 3: case GL_RGB: return 3;
    case 4: case GL_RGBA: case MGL_UBYTE_BGRA: case 0x80e1: return 4;
    default: return 0;
    }
}

static void unpackTexel(GLcontext gl, UBYTE* dest, const UBYTE* src, GLenum format, GLenum type)
{
    if (type != GL_UNSIGNED_BYTE) {
        unsigned packed = ((unsigned)src[0] << 8) | src[1];
        if (type == MGL_UNSIGNED_SHORT_5_6_5 || type == 0x8363) {
            unsigned r = packed >> 11, g = packed >> 5 & 63, b = packed & 31;
            dest[0] = (r << 3) | (r >> 2);
            dest[1] = (g << 2) | (g >> 4);
            dest[2] = (b << 3) | (b >> 2);
            dest[3] = 255;
        } else {
            /* The MiniGL vendor token is ARGB4. GL_UNSIGNED_SHORT_4_4_4_4 is RGBA4. */
            if (type == MGL_UNSIGNED_SHORT_4_4_4_4) {
                packed = ((packed << 4) | (packed >> 12)) & 0xffff;
            }
            dest[0] = (packed >> 12) * 17;
            dest[1] = ((packed >> 8) & 15) * 17;
            dest[2] = ((packed >> 4) & 15) * 17;
            dest[3] = (packed & 15) * 17;
        }
    } else if (format == GL_COLOR_INDEX) {
        const UBYTE* pal = gl->PaletteData;
        if (*src < gl->PaletteSize) {
            memcpy(dest, pal + 4 * *src, 4);
        } else {
            dest[0] = dest[1] = dest[2] = 0;
            dest[3] = 255;
        }
    } else if (format == 4 || format == GL_RGBA) {
        memcpy(dest, src, 4);
    } else if (format == MGL_UBYTE_BGRA || format == 0x80e1) {
        dest[0] = src[2]; dest[1] = src[1]; dest[2] = src[0]; dest[3] = src[3];
    } else if (format == 3 || format == GL_RGB) {
        memcpy(dest, src, 3);
        dest[3] = 255;
    } else {
        dest[0] = dest[1] = dest[2] = format == GL_ALPHA ? 255 : src[0];
        dest[3] = format == GL_ALPHA ? src[0] : (format == GL_LUMINANCE_ALPHA || format == 2 ? src[1] : 255);
    }
}

static BOOL upload(GLcontext gl, struct TextureLevel* image, int x, int y, int width, int height, GLenum format,
    GLenum type, const void* pixels)
{
    unsigned bpp = pixelBytes(format, type);
    if (!bpp) {
        GLFlagError(gl, 1, GL_INVALID_ENUM);
        return FALSE;
    }
    if (format == GL_COLOR_INDEX && !gl->PaletteSize) {
        GLFlagError(gl, 1, GL_INVALID_OPERATION);
        return FALSE;
    }
    if (!width || !height || !pixels) {
        return TRUE;
    }

    unsigned align = gl->UnpackAlign;
    uint64_t row = (uint64_t)(gl->CurUnpackRowLength ? gl->CurUnpackRowLength : width) * bpp;
    row = (row + align - 1) & ~(uint64_t)(align - 1);
    uint64_t offset = row * gl->CurUnpackSkipRows + (uint64_t)bpp * gl->CurUnpackSkipPixels;
    if ((uint64_t)(uintptr_t)pixels + offset + row * (height - 1) + bpp * width > UINT32_MAX) {
        GLFlagError(gl, 1, GL_INVALID_VALUE);
        return FALSE;
    }

    const UBYTE* in = (const UBYTE*)pixels + (ULONG)offset;
    UBYTE* out = image->data + y * image->pitch + x * 4;
    for (int i = 0; i < height; ++i) {
        if (!image->opaque && !image->alphaOnly && !image->luminance &&
            type == GL_UNSIGNED_BYTE && (format == 4 || format == GL_RGBA)) {
            memcpy(out, in, width * 4);
        } else {
            for (int j = 0; j < width; ++j) {
                UBYTE* texel = out + 4 * j;
                unpackTexel(gl, texel, in + bpp * j, format, type);
                if (image->opaque) {
                    texel[3] = 255;
                }
                if (image->alphaOnly) {
                    texel[0] = texel[1] = texel[2] = 255;
                } else if (image->luminance) {
                    texel[1] = texel[2] = texel[0];
                }
            }
        }
        out += image->pitch;
        in += (ULONG)row;
    }
    return TRUE;
}

void GLTexImage2D(GLcontext gl, GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
    GLint border, GLenum format, GLenum type, const GLvoid* pixels)
{
    if (target != GL_TEXTURE_2D || gl->CurrentPrimitive != GL_BASE) {
        GLFlagError(gl, 1, target != GL_TEXTURE_2D ? GL_INVALID_ENUM : GL_INVALID_OPERATION);
        return;
    }
    if (level < 0 || level >= 13 || width < 0 || width > (4096 >> level) || height < 0 || height > (4096 >> level) || border) {
        GLFlagError(gl, 1, GL_INVALID_VALUE);
        return;
    }
    GLuint name = gl->ActiveTexture ? gl->VirtualBinding : gl->CurrentBinding;
    struct Texture* texture = (struct Texture*)gl->textureObjects[name];
    if (!texture) {
        texture = (struct Texture*)tex_NewObject(gl, name);
        if (!texture) {
            GLFlagError(gl, 1, GL_OUT_OF_MEMORY);
            return;
        }
    }

    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    struct TextureLevel image = { .width = width, .height = height, .pitch = ((ULONG)width * 4 + 63) & ~63UL };
    ULONG size = image.pitch * height + 255;
    if (width && height) {
        image.allocation = allocDrawableMemory(nv->drawable, size);
        if (!image.allocation) {
            GLFlagError(gl, 1, GL_OUT_OF_MEMORY);
            return;
        }
        image.data = (UBYTE*)(((ULONG)image.allocation + 255) & ~255UL);
    }
    BOOL luminance = internalformat == 1 || internalformat == GL_LUMINANCE || internalformat == GL_LUMINANCE8;
    image.luminance = luminance || internalformat == 2 || internalformat == GL_LUMINANCE_ALPHA ||
        internalformat == GL_LUMINANCE8_ALPHA8;
    image.opaque = luminance || internalformat == GL_RGB || internalformat == 3 ||
        internalformat == GL_RGB5 || internalformat == GL_RGB8;
    image.alphaOnly = internalformat == GL_ALPHA || internalformat == GL_ALPHA8;
    if (!upload(gl, &image, 0, 0, width, height, format, type, pixels)) {
        if (image.allocation) {
            freeDrawableMemory(nv->drawable, image.allocation);
        }
        return;
    }
    releaseRTGImage(drawableProvider(nv->drawable), texture->providerImage);
    texture->providerImage = NULL;
    releaseLevel(nv, &texture->levels[level]);
    texture->levels[level] = image;
    if (image.allocation) {
        nv->texture_bytes += size;
        if (nv->texture_peak < nv->texture_bytes) {
            nv->texture_peak = nv->texture_bytes;
        }
    }
    if (!level) {
        texture->state.width = width;
        texture->state.height = height;
        texture->state.resident = image.allocation != NULL;
        texture->state.no_alpha = image.opaque;
    }
    gl->backend.bound_texture[gl->ActiveTexture] = &texture->state;
}

void GLTexSubImage2D(GLcontext gl, GLenum target, GLint level, GLint x, GLint y, GLsizei width, GLsizei height,
    GLenum format, GLenum type, const GLvoid* pixels)
{
    if (target != GL_TEXTURE_2D || gl->CurrentPrimitive != GL_BASE) {
        GLFlagError(gl, 1, target != GL_TEXTURE_2D ? GL_INVALID_ENUM : GL_INVALID_OPERATION);
        return;
    }
    struct Texture* texture = (struct Texture*)tex_Bound(gl);
    if (!texture || level < 0 || level >= 13 || x < 0 || y < 0 || width < 0 || height < 0) {
        GLFlagError(gl, 1, GL_INVALID_VALUE);
        return;
    }
    struct TextureLevel* image = &texture->levels[level];
    if (x > image->width || y > image->height || width > image->width - x || height > image->height - y) {
        GLFlagError(gl, 1, GL_INVALID_VALUE);
        return;
    }

    struct NvidiaContext* nv = (struct NvidiaContext*)gl;
    if (nv->pending_count && (nv->pending_state.textures[0].rgba == image->data ||
        nv->pending_state.textures[1].rgba == image->data) && !submitPendingTriangles(nv)) {
        return;
    }
    if (!drawableProvider(nv->drawable) && !waitDrawableGpu(nv->drawable)) {
        GLFlagError(gl, 1, GL_INVALID_OPERATION);
        return;
    }
    if (upload(gl, image, x, y, width, height, format, type, pixels)) {
        releaseRTGImage(drawableProvider(nv->drawable), texture->providerImage);
        texture->providerImage = NULL;
    }
}
#define MGL_TEXTURE_GEN_MODE_SPEC 0x2500
static GLubyte *tex_ReadFramebufferRGBA(GLcontext context, GLint x, GLint y,
                                        GLsizei width, GLsizei height)
{
	GLubyte *scratch;
	size_t n = (size_t)(width * height);
	size_t i;
	extern void mgl_ReadPixelsTightRGBA(GLcontext context, GLint x, GLint y, GLsizei width, GLsizei height, GLubyte *pixels);

	scratch = (GLubyte *)malloc(n * 4);
	if (!scratch)
	{
		GLFlagError(context, 1, GL_OUT_OF_MEMORY);
		return NULL;
	}

	for (i = 0; i < n; i++)
	{
		scratch[i * 4 + 0] = 0;
		scratch[i * 4 + 1] = 0;
		scratch[i * 4 + 2] = 0;
		scratch[i * 4 + 3] = 255;
	}

	mgl_ReadPixelsTightRGBA(context, x, y, width, height, scratch);
	return scratch;
}

static void tex_UploadCopiedRect(GLcontext context, GLenum target, GLint level,
                                 GLint xoffset, GLint yoffset, GLint internalformat,
                                 GLsizei width, GLsizei height,
                                 const GLubyte *scratch, int defining)
{
	GLint save_rowlen = context->CurUnpackRowLength;
	GLint save_skipx  = context->CurUnpackSkipPixels;
	GLint save_skipy  = context->CurUnpackSkipRows;
	GLint save_align  = context->UnpackAlign;

	context->CurUnpackRowLength  = 0;
	context->CurUnpackSkipPixels = 0;
	context->CurUnpackSkipRows   = 0;
	context->UnpackAlign         = 1;

	if (defining)
		GLTexImage2D(context, target, level, internalformat,
		             width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, scratch);
	else
		GLTexSubImage2D(context, target, level, xoffset, yoffset,
		                width, height, GL_RGBA, GL_UNSIGNED_BYTE, scratch);

	context->CurUnpackRowLength  = save_rowlen;
	context->CurUnpackSkipPixels = save_skipx;
	context->CurUnpackSkipRows   = save_skipy;
	context->UnpackAlign         = save_align;
}

static int tex_CopyArgsBad(GLcontext context, GLenum target,
                           GLsizei width, GLsizei height)
{
	if (target != GL_TEXTURE_2D)
	{
		GLFlagError(context, 1, GL_INVALID_ENUM);
		return 1;
	}
	if (width < 0 || height < 0)
	{
		GLFlagError(context, 1, GL_INVALID_VALUE);
		return 1;
	}
	return (width == 0 || height == 0);
}

void GLCopyTexSubImage2D(GLcontext context, GLenum target, GLint level,
                         GLint xoffset, GLint yoffset,
                         GLint x, GLint y, GLsizei width, GLsizei height)
{
	GLubyte *scratch;

	if (tex_CopyArgsBad(context, target, width, height))
		return;

	scratch = tex_ReadFramebufferRGBA(context, x, y, width, height);
	if (!scratch) return;

	tex_UploadCopiedRect(context, target, level, xoffset, yoffset, 0,
	                     width, height, scratch, 0);
	free(scratch);
}

void GLCopyTexImage2D(GLcontext context, GLenum target, GLint level,
                      GLenum internalformat, GLint x, GLint y,
                      GLsizei width, GLsizei height, GLint border)
{
	GLubyte *scratch;

	if (tex_CopyArgsBad(context, target, width, height))
		return;

	if (border != 0)
	{
		GLFlagError(context, 1, GL_INVALID_VALUE);
		return;
	}

	scratch = tex_ReadFramebufferRGBA(context, x, y, width, height);
	if (!scratch) return;

	tex_UploadCopiedRect(context, target, level, 0, 0, (GLint)internalformat,
	                     width, height, scratch, 1);
	free(scratch);
}

void GLTexGeni(GLcontext context, GLenum coord, GLenum mode, GLenum map)
{
	if (mode != GL_TEXTURE_GEN_MODE && mode != MGL_TEXTURE_GEN_MODE_SPEC)
	{
		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}

	if (coord == GL_S)
		context->TexGenModeS = map;
	else if (coord == GL_T)
		context->TexGenModeT = map;
	else
	{
		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}
}

void GLTexGenfv(GLcontext context, GLenum coord, GLenum pname, const GLfloat *params)
{
	GLfloat *dst;
	GLfloat inv[16];
	int i;

	if (params == NULL)
	{
		GLFlagError(context, 1, GL_INVALID_VALUE);
		return;
	}

	if (pname == GL_TEXTURE_GEN_MODE || pname == MGL_TEXTURE_GEN_MODE_SPEC)
	{
		GLTexGeni(context, coord, GL_TEXTURE_GEN_MODE, (GLenum)params[0]);
		return;
	}

	if (coord != GL_S && coord != GL_T)
	{
		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}

	if (pname == GL_OBJECT_PLANE)
	{
		dst = (coord == GL_S) ? context->ObjectPlaneS : context->ObjectPlaneT;
		for (i = 0; i < 4; i++)
			dst[i] = params[i];
		return;
	}

	if (pname == GL_EYE_PLANE)
	{
		dst = (coord == GL_S) ? context->EyePlaneS : context->EyePlaneT;

		if (!m_Invert4(CurrentMV->v, inv))
		{

			GLFlagError(context, 1, GL_INVALID_OPERATION);
			return;
		}

		for (i = 0; i < 4; i++)
			dst[i] = params[0]*inv[i*4 + 0] + params[1]*inv[i*4 + 1]
			       + params[2]*inv[i*4 + 2] + params[3]*inv[i*4 + 3];
		return;
	}

	GLFlagError(context, 1, GL_INVALID_ENUM);
}

static int tex_PaletteTypeAccepted(GLenum type)
{
	switch (type)
	{
		case GL_UNSIGNED_BYTE:  case GL_BYTE:
		case GL_UNSIGNED_SHORT: case GL_SHORT:
		case GL_UNSIGNED_INT:   case GL_INT:
		case GL_FLOAT:
			return 1;
	}
	return 0;
}

static int tex_PaletteSourceComponents(GLenum format)
{
	switch (format)
	{
		case GL_RED: case GL_GREEN: case GL_BLUE:
		case GL_ALPHA: case GL_LUMINANCE:
			return 1;
		case GL_LUMINANCE_ALPHA: return 2;
		case GL_RGB:             return 3;
		case GL_RGBA:            return 4;
	}
	return 0;
}

static GLenum tex_PaletteBaseFormat(GLint internalformat)
{
	switch (internalformat)
	{
		case GL_ALPHA: case GL_ALPHA8:                        return GL_ALPHA;

		case 1: case GL_LUMINANCE: case GL_LUMINANCE8:        return GL_LUMINANCE;
		case 2: case GL_LUMINANCE_ALPHA:
		case GL_LUMINANCE8_ALPHA8:                            return GL_LUMINANCE_ALPHA;
		case GL_INTENSITY: case GL_INTENSITY8:                return GL_INTENSITY;
		case 3: case GL_RGB: case GL_RGB5: case GL_RGB8:      return GL_RGB;
		case 4: case GL_RGBA: case GL_RGB5_A1: case GL_RGBA8: return GL_RGBA;
	}
	return 0;
}

static GLubyte tex_PaletteComponent(const GLvoid *data, GLenum type, int n)
{
	switch (type)
	{
		case GL_UNSIGNED_BYTE:
			return ((const GLubyte *)data)[n];
		case GL_BYTE:
		{

			GLint c = 2 * (GLint)(signed char)((const GLubyte *)data)[n] + 1;
			return (GLubyte)(c <= 0 ? 0 : c);
		}
		case GL_UNSIGNED_SHORT:
			return (GLubyte)(((GLuint)((const GLushort *)data)[n] * 255u + 32767u) / 65535u);
		case GL_SHORT:
		{
			GLint c = 2 * (GLint)((const GLshort *)data)[n] + 1;
			return (GLubyte)(c <= 0 ? 0 : ((GLuint)c * 255u + 32767u) / 65535u);
		}
		case GL_UNSIGNED_INT:
			return (GLubyte)(((((const GLuint *)data)[n] >> 16) * 255u + 32767u) / 65535u);
		case GL_INT:
		{
			GLint c = ((const GLint *)data)[n];
			return (GLubyte)(c <= 0 ? 0 : ((((GLuint)c) >> 15) * 255u + 32767u) / 65535u);
		}
		case GL_FLOAT:
		{
			GLfloat f = ((const GLfloat *)data)[n];
			GLfloat v;
			GLint i;
			if (!(f > 0.0f)) return 0;
			if (f >= 1.0f)   return 255;
			v = f * 255.0f;
			i = (GLint)v;
			if (v - (GLfloat)i >= 0.5f) i++;
			return (GLubyte)i;
		}
	}
	return 0;
}

void GLColorTable(GLcontext context, GLenum target, GLenum internalformat, GLint width, GLenum format, GLenum type, GLvoid *data)
{
	GLubyte *where;
	GLenum base;
	int ncomp, i;

	if (width < 0 || width > 256) { GLFlagError(context, 1, GL_INVALID_VALUE); return; }

	if (target != GL_COLOR_TABLE && target != GL_SHARED_TEXTURE_PALETTE_EXT
	    && target != GL_TEXTURE_2D)
	{
		GLFlagError(context, 1, GL_INVALID_OPERATION);
		return;
	}

	base  = tex_PaletteBaseFormat((GLint)internalformat);
	ncomp = tex_PaletteSourceComponents(format);
	if (base == 0 || ncomp == 0 || !tex_PaletteTypeAccepted(type))
	{
		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}

	where = (GLubyte *)context->PaletteData;
	if (where == NULL) { GLFlagError(context, 1, GL_INVALID_OPERATION); return; }

	for (i = 0; i < width; i++)
	{
		int k = i * ncomp;
		GLubyte r = 0, g = 0, b = 0, a = 255;

		switch (format)
		{
			case GL_RED:   r = tex_PaletteComponent(data, type, k); break;
			case GL_GREEN: g = tex_PaletteComponent(data, type, k); break;
			case GL_BLUE:  b = tex_PaletteComponent(data, type, k); break;
			case GL_ALPHA: a = tex_PaletteComponent(data, type, k); break;
			case GL_LUMINANCE:
				r = g = b = tex_PaletteComponent(data, type, k);
				break;
			case GL_LUMINANCE_ALPHA:
				r = g = b = tex_PaletteComponent(data, type, k);
				a = tex_PaletteComponent(data, type, k + 1);
				break;
			case GL_RGB:
				r = tex_PaletteComponent(data, type, k);
				g = tex_PaletteComponent(data, type, k + 1);
				b = tex_PaletteComponent(data, type, k + 2);
				break;
			case GL_RGBA:
				a = tex_PaletteComponent(data, type, k);
				r = tex_PaletteComponent(data, type, k + 1);
				g = tex_PaletteComponent(data, type, k + 2);
				b = tex_PaletteComponent(data, type, k + 3);
				break;
		}

		switch (base)
		{
			case GL_ALPHA:           r = g = b = 255;    break;
			case GL_LUMINANCE:       g = b = r; a = 255; break;
			case GL_LUMINANCE_ALPHA: g = b = r;          break;
			case GL_INTENSITY:       g = b = a = r;      break;
			case GL_RGB:             a = 255;            break;
		}

		*where++ = r;
		*where++ = g;
		*where++ = b;
		*where++ = a;
	}
	context->PaletteFormat = base;
	context->PaletteSize   = width;
}

void GLActiveTextureARB(GLcontext context, GLenum unit)
{
    if (unit < GL_TEXTURE0_ARB || unit >= GL_TEXTURE0_ARB + MAX_TEXUNIT)
    {
        GLFlagError(context, 1, GL_INVALID_ENUM);
        return;
    }

    context->ActiveTexture = unit - GL_TEXTURE0_ARB;
}

void GLPrioritizeTextures(GLcontext context, GLsizei n, const GLuint *textures, const GLclampf *priorities)
{
	if (context->CurrentPrimitive != GL_BASE)
	{
		GLFlagError(context, 1, GL_INVALID_OPERATION);
		return;
	}

	if (n < 0)
	{
		GLFlagError(context, 1, GL_INVALID_VALUE);
		return;
	}
}

void GLTexEnvi(GLcontext context, GLenum target, GLenum pname, GLint param)
{

	if (target != GL_TEXTURE_ENV)
	{
		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}

	if (pname == GL_TEXTURE_ENV_COLOR)
	{

		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}

	if (pname != GL_TEXTURE_ENV_MODE)
	{

		GLFlagError(context, 1, GL_INVALID_ENUM);
		return;
	}

	switch (param)
	{
		case GL_MODULATE:
		case GL_DECAL:
		case GL_REPLACE:
		case GL_BLEND:
		case GL_ADD:
			break;

		default:

			GLFlagError(context, 1, GL_INVALID_ENUM);
			return;
	}


	context->TexEnv[context->ActiveTexture] = (GLenum)param;

	tex_SetEnv(context, param);
}

void MGLDrawMultitexBuffer(GLcontext gl, GLenum src, GLenum dst, GLenum env)
{
    if (env != GL_MODULATE && env != GL_DECAL && env != GL_REPLACE) {
        GLFlagError(gl, 1, GL_INVALID_ENUM);
        return;
    }
    gl->TexEnv[1] = env;
    GLBlendFunc(gl, src, dst);
}

BOOL bindContextTextures(struct NvidiaContext* nv, BOOL provider)
{
    GLcontext gl = &nv->gl;
    nv->texture_units = 0;
    nv->replace_color = 0;
    for (unsigned i = 0; i < 2; ++i) {
        nv->render.textures[i] = (struct G84TextureView){0};
    }
    for (unsigned unit = 0; unit < 2; ++unit) {
        if (!gl->Texture2D_State[unit]) {
            continue;
        }
        struct Texture* tex = (struct Texture*)gl->textureObjects[unit ? gl->VirtualBinding : gl->CurrentBinding];
        if (!tex || !tex->levels[0].data) {
            continue;
        }
        GLenum mode = gl->TexEnv[unit];
        if (mode == GL_REPLACE) {
            /* An RGB replacement keeps the incoming alpha. If a previous
             * stage supplies it, retain that stage and combine on the GPU. */
            if (provider && tex->levels[0].alphaOnly) {
                if (!nv->texture_units) {
                    nv->replace_color = 0xff000000UL;
                }
            } else if (!provider || !nv->texture_units || !tex->levels[0].opaque) {
                nv->texture_units = 0;
                nv->replace_color = tex->levels[0].opaque ? 0x00ffffffUL : 0xffffffffUL;
            }
        } else if (mode != GL_MODULATE &&
            (!provider || (mode != GL_ADD && mode != GL_BLEND && mode != GL_DECAL))) {
            return FALSE;
        }
        unsigned index = nv->texture_units++;
        nv->source_unit[index] = unit;
        nv->render.textures[index] = (struct G84TextureView) {
            .rgba = tex->levels[0].data, .pitch = tex->levels[0].pitch,
            .width = tex->levels[0].width, .height = tex->levels[0].height,
            .clamp_s = tex->state.wrap_s != V3D_TEXWRAP_REPEAT,
            .clamp_t = tex->state.wrap_t != V3D_TEXWRAP_REPEAT,
            .min_linear = tex->state.min_filter == V3D_TEXFILTER_LINEAR || tex->state.min_filter == V3D_TEXFILTER_LINEAR_MIPMAP,
            .mag_linear = tex->state.mag_filter == V3D_TEXFILTER_LINEAR
        };
    }
    return TRUE;
}

static BOOL prepareProviderImage(struct RTGDrawable* owner, struct Texture* texture, BOOL mip)
{
    /* A non-mipmapped sampler reads level zero of the same image. */
    if (texture->providerImage && (!mip || texture->providerComplete)) {
        return TRUE;
    }

    unsigned width = texture->levels[0].width, height = texture->levels[0].height;
    unsigned count = 0;
    struct RTGImageLevel levels[13];

    for (;;) {
        if (count == sizeof(levels) / sizeof(levels[0])) {
            return FALSE;
        }

        const struct TextureLevel* level = &texture->levels[count];
        if (level->width != width || level->height != height || !level->data) {
            return FALSE;
        }

        levels[count++] = (struct RTGImageLevel){level->data, width, height, level->pitch};
        if (!mip || (width == 1 && height == 1)) {
            break;
        }

        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
    }

    struct RTGImage* next = createRTGImage(owner, levels, count);
    if (!next) {
        return FALSE;
    }

    releaseRTGImage(owner, texture->providerImage);
    texture->providerImage = next;
    texture->providerComplete = width == 1 && height == 1;

    return TRUE;
}

BOOL bindProviderTextures(struct NvidiaContext* nv, struct RTGBoundImage* bindings)
{
    struct RTGDrawable* owner = drawableProvider(nv->drawable);
    GLcontext gl = &nv->gl;
    for (unsigned i = 0; i < nv->texture_units; ++i) {
        unsigned unit = nv->source_unit[i];
        struct Texture* texture = (struct Texture*)gl->textureObjects[unit ? gl->VirtualBinding : gl->CurrentBinding];
        const V3DTexture* state = &texture->state;
        BOOL mip = state->min_filter == V3D_TEXFILTER_NEAREST_MIPMAP ||
            state->min_filter == V3D_TEXFILTER_LINEAR_MIPMAP;
        BOOL linear = state->min_filter == V3D_TEXFILTER_LINEAR ||
            state->min_filter == V3D_TEXFILTER_LINEAR_MIPMAP;

        if (!prepareProviderImage(owner, texture, mip)) {
            return FALSE;
        }

        bindings[i] = (struct RTGBoundImage){.image = texture->providerImage, .sampler = {
            .minFilter = mip ? 0x2700 + linear + 2 * !state->mip_filter_nearest : GL_NEAREST + linear,
            .magFilter = state->mag_filter == V3D_TEXFILTER_LINEAR ? GL_LINEAR : GL_NEAREST,
            .wrapS = state->wrap_s == V3D_TEXWRAP_REPEAT ? GL_REPEAT : 0x812f,
            .wrapT = state->wrap_t == V3D_TEXWRAP_REPEAT ? GL_REPEAT : 0x812f}};

        /* Capture the active unit's environment with the image. An alpha-only
         * texture has white RGB, so modulation affects just the alpha. */
        if (texture->levels[0].alphaOnly) {
            if (i && gl->TexEnv[unit] == GL_REPLACE) {
                bindings[i].mode = RTG_REPLACE_ALPHA;
            }
        } else {
            switch (gl->TexEnv[unit]) {
                case GL_ADD:
                    bindings[i].mode = RTG_ADD;
                    break;
                case GL_BLEND:
                    bindings[i].mode = RTG_BLEND;
                    memcpy(bindings[i].environment, gl->TexEnvColor[unit], 3 * sizeof(float));
                    break;
                case GL_DECAL:
                    bindings[i].mode = RTG_DECAL;
                    break;
                case GL_REPLACE:
                    if (i) {
                        bindings[i].mode = RTG_DECAL;
                    }
                    break;
            }
        }
    }
    return TRUE;
}
