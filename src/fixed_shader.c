/* SPDX-License-Identifier: MPL-2.0 */
#include "fixed_shader.h"
#include "rtg_drawable.h"

#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#define VERTEX_INPUTS \
    "#version 300 es\n" \
    "layout(location = 0) in vec4 position;\n" \
    "layout(location = 1) in float packedColor;\n" \
    "layout(location = 2) in vec4 coordinates;\n" \
    "out highp vec4 color;\n" \
    "out highp vec4 uv;\n"

#define VERTEX_COLOR \
    "    uint rgba = floatBitsToUint(packedColor);\n" \
    "    color = vec4(uvec4(rgba, rgba >> 8u, rgba >> 16u, rgba >> 24u) & 255u) / 255.0;\n"

const char fixedVertexSource[] =
    VERTEX_INPUTS
    "void main() {\n"
    "    gl_Position = position;\n"
    VERTEX_COLOR
    "    uv = coordinates;\n"
    "}\n";

const char sphereVertexSource[] =
    VERTEX_INPUTS
    "uniform mat4 combined;\n"
    "uniform mat4 modelView;\n"
    "uniform mat3 normalMatrix;\n"
    "void main() {\n"
    "    gl_Position = combined * position;\n"
    VERTEX_COLOR
    "    vec3 eye = (modelView * position).xyz;\n"
    "    vec3 normal = normalMatrix * coordinates.xyz;\n"
    "    vec3 r = reflect(eye, normal);\n"
    "    r.z += length(eye);\n"
    "    float len = length(r);\n"
    "    float scale = len > 0.0 ? 0.5 / len : 0.0;\n"
    "    uv = vec4(0.5 + r.xy * scale, 0.0, 0.0);\n"
    "}\n";

#define FRAGMENT(inputs, value, uniforms, test) \
    "#version 300 es\n" \
    "precision highp float;\n" \
    "in vec4 color;\n" \
    inputs uniforms \
    "out vec4 result;\n" \
    "void main() { result = " value ";" test " }\n"

#define FIRST_IMAGE "in vec4 uv;\nuniform sampler2D firstImage;\n"
#define SECOND_IMAGE "uniform sampler2D secondImage;\n"
#define FIRST_COLOR "color * texture(firstImage, uv.xy)"
#define SECOND_COLOR " * texture(secondImage, uv.zw)"

const char* const fixedFragmentSources[] = {
    FRAGMENT("", "color", "", ""),
    FRAGMENT(FIRST_IMAGE, FIRST_COLOR, "", ""),
    FRAGMENT(FIRST_IMAGE SECOND_IMAGE, FIRST_COLOR SECOND_COLOR, "", "")
};

#define ALPHA_UNIFORM "uniform vec4 alphaTest;\n"
#define ALPHA_TEST \
    "\n    float pass = result.a < alphaTest.x ? alphaTest.y :\n" \
    "        (result.a == alphaTest.x ? alphaTest.z : alphaTest.w);\n" \
    "    if (pass == 0.0) discard;\n"

const char* const fixedAlphaFragmentSources[] = {
    FRAGMENT("", "color", ALPHA_UNIFORM, ALPHA_TEST),
    FRAGMENT(FIRST_IMAGE, FIRST_COLOR, ALPHA_UNIFORM, ALPHA_TEST),
    FRAGMENT(FIRST_IMAGE SECOND_IMAGE, FIRST_COLOR SECOND_COLOR, ALPHA_UNIFORM, ALPHA_TEST)
};

/* Recover the same interpolated clip W that V3D supplies to its fragment
 * shader. Fog applies to the final textured RGB, preserving fragment alpha. */
#define FOG_UNIFORMS "uniform vec4 fogColor;\nuniform vec4 fogParams;\n"
#define FOG_BLEND \
    "\n    float distanceW = 1.0 / gl_FragCoord.w;\n" \
    "    float linear = fogParams.x + fogParams.y * distanceW;\n" \
    "    float exponential = exp2((fogParams.z + fogParams.w * distanceW) * distanceW);\n" \
    "    float factor = clamp(mix(exponential, linear, fogColor.w), 0.0, 1.0);\n" \
    "    result.rgb = mix(fogColor.rgb, result.rgb, factor);\n"

const char* const fixedFogFragmentSources[2][3] = {
    {
        FRAGMENT("", "color", FOG_UNIFORMS, FOG_BLEND),
        FRAGMENT(FIRST_IMAGE, FIRST_COLOR, FOG_UNIFORMS, FOG_BLEND),
        FRAGMENT(FIRST_IMAGE SECOND_IMAGE, FIRST_COLOR SECOND_COLOR, FOG_UNIFORMS, FOG_BLEND)
    },
    {
        FRAGMENT("", "color", ALPHA_UNIFORM FOG_UNIFORMS, ALPHA_TEST FOG_BLEND),
        FRAGMENT(FIRST_IMAGE, FIRST_COLOR, ALPHA_UNIFORM FOG_UNIFORMS, ALPHA_TEST FOG_BLEND),
        FRAGMENT(FIRST_IMAGE SECOND_IMAGE, FIRST_COLOR SECOND_COLOR, ALPHA_UNIFORM FOG_UNIFORMS,
            ALPHA_TEST FOG_BLEND)
    }
};

static char* append(char* end, const char* text)
{
    while ((*end = *text++) != '\0') {
        ++end;
    }
    return end;
}

/* Build only the requested combination, once when the program is linked.
 * The environment colors are uniforms, so changing a color never recompiles. */
char* createEnvironmentShader(const struct RTGBoundImage* textures, unsigned units, BOOL alpha, BOOL fog)
{
    static const char* const sample[] = {
        "    texel = texture(firstImage, uv.xy);\n",
        "    texel = texture(secondImage, uv.zw);\n"
    };
    static const char* const blend[] = {
        "    result.rgb = mix(result.rgb, firstEnv.rgb, texel.rgb);\n",
        "    result.rgb = mix(result.rgb, secondEnv.rgb, texel.rgb);\n"
    };
    if (!units || units > 2 || !textures) {
        return NULL;
    }

    const char* parts[16];
    unsigned count = 0;
    parts[count++] = "#version 300 es\nprecision highp float;\nin vec4 color;\n" FIRST_IMAGE;
    if (units == 2) {
        parts[count++] = SECOND_IMAGE;
    }
    for (unsigned i = 0; i < units; ++i) {
        if (textures[i].mode == RTG_BLEND) {
            parts[count++] = i ? "uniform vec4 secondEnv;\n" : "uniform vec4 firstEnv;\n";
        }
    }
    if (alpha) {
        parts[count++] = ALPHA_UNIFORM;
    }
    if (fog) {
        parts[count++] = FOG_UNIFORMS;
    }

    parts[count++] = "out vec4 result;\nvoid main() {\n    vec4 texel;\n    result = color;\n";
    for (unsigned i = 0; i < units; ++i) {
        parts[count++] = sample[i];
        switch (textures[i].mode) {
            case RTG_MODULATE:
                parts[count++] = "    result *= texel;\n";
                break;
            case RTG_ADD:
                parts[count++] = "    result.rgb = min(result.rgb + texel.rgb, vec3(1.0));\n"
                                 "    result.a *= texel.a;\n";
                break;
            case RTG_BLEND:
                parts[count++] = blend[i];
                parts[count++] = "    result.a *= texel.a;\n";
                break;
            case RTG_DECAL:
                parts[count++] = "    result.rgb = mix(result.rgb, texel.rgb, texel.a);\n";
                break;
            case RTG_REPLACE_ALPHA:
                parts[count++] = "    result.a = texel.a;\n";
                break;
            default:
                return NULL;
        }
    }
    if (alpha) {
        parts[count++] = ALPHA_TEST;
    }
    if (fog) {
        parts[count++] = FOG_BLEND;
    }
    parts[count++] = "}\n";

    ULONG size = 1;
    for (unsigned i = 0; i < count; ++i) {
        size += strlen(parts[i]);
    }
    char* source = AllocVec(size, MEMF_ANY);
    if (source) {
        char* end = source;
        for (unsigned i = 0; i < count; ++i) {
            end = append(end, parts[i]);
        }
    }
    return source;
}

struct ShaderImage {
    UBYTE* data;
    ULONG size;
};

static struct ShaderImage cache[sizeof(fixedFragmentSources) / sizeof(*fixedFragmentSources)];

static BOOL writeSource(const char* path, const char* text)
{
    BPTR file = Open((STRPTR)path, MODE_NEWFILE);
    if (!file) {
        return FALSE;
    }

    LONG size = strlen(text);
    BOOL ok = !size || Write(file, (APTR)text, size) == size;
    return Close(file) && ok;
}

static struct ShaderImage readImage(const char* path)
{
    struct ShaderImage image = {0};
    BPTR file = Open((STRPTR)path, MODE_OLDFILE);
    if (!file) {
        return image;
    }

    if (Seek(file, 0, OFFSET_END) != -1) {
        LONG size = Seek(file, 0, OFFSET_BEGINNING);
        if (size > 0 && size <= 4096) {
            image.data = AllocVec(size, MEMF_ANY);
            if (image.data && Read(file, image.data, size) == size) {
                image.size = size;
            } else {
                FreeVec(image.data);
                image.data = NULL;
            }
        }
    }

    Close(file);
    return image;
}

static BOOL runCompiler(const char* command)
{
    BPTR input = Open("NIL:", MODE_OLDFILE);
    BPTR output = Open("NIL:", MODE_NEWFILE);
    BOOL ok = FALSE;

    if (input && output) {
        const struct TagItem tags[] = {
            {SYS_Input, input}, {SYS_Output, output}, {NP_StackSize, 4UL * 1024 * 1024},
            {NP_WindowPtr, (ULONG)-1}, {TAG_DONE, 0}
        };
        ok = SystemTagList((STRPTR)command, tags) == 0;
    }

    if (output) {
        Close(output);
    }
    if (input) {
        Close(input);
    }
    return ok;
}

static void makePath(char* path, const char* directory, const char* name)
{
    append(append(path, directory), name);
}

static struct ShaderImage compileShader(unsigned textures)
{
    struct ShaderImage image = {0};
    struct Task* task = FindTask(NULL);
    if (task->tc_Node.ln_Type != NT_PROCESS) {
        return image;
    }

    BPTR compiler = Lock("LIBS:gm206glslc", ACCESS_READ);
    if (!compiler) {
        return image;
    }
    UnLock(compiler);

    static const char digits[] = "0123456789abcdef";
    char directory[] = "RAM:MiniGL-00000000";
    for (unsigned i = 0; i < 8; ++i) {
        directory[sizeof(directory) - 2 - i] = digits[((ULONG)task >> (4 * i)) & 15];
    }
    BPTR lock = CreateDir(directory);
    if (!lock) {
        return image;
    }
    UnLock(lock);

    char vs[32], fs[32], bindings[32], program[32];
    makePath(vs, directory, "/fixed.vert");
    makePath(fs, directory, "/fixed.frag");
    makePath(bindings, directory, "/bindings");
    makePath(program, directory, "/fixed.nvgp");

    char command[sizeof("LIBS:gm206glslc ES300 ") + sizeof(vs) + sizeof(fs) + sizeof(bindings) + sizeof(program)];
    char* end = append(command, "LIBS:gm206glslc ES300 ");
    end = append(append(end, vs), " ");
    end = append(append(end, fs), " ");
    end = append(append(end, bindings), " ");
    append(end, program);

    if (writeSource(vs, fixedVertexSource) && writeSource(fs, fixedFragmentSources[textures]) &&
        writeSource(bindings, "") && runCompiler(command)) {
        image = readImage(program);
    }

    DeleteFile(program);
    DeleteFile(bindings);
    DeleteFile(fs);
    DeleteFile(vs);
    DeleteFile(directory);
    return image;
}

struct NvidiaProgramHandle* createFixedShader(struct Library* card, const struct RenderInfo* surface,
    unsigned textures)
{
    if (textures >= sizeof(cache) / sizeof(*cache)) {
        return NULL;
    }

    Forbid();
    struct ShaderImage image = cache[textures];
    Permit();

    if (!image.size) {
        struct ShaderImage compiled = compileShader(textures);
        if (!compiled.size) {
            return NULL;
        }

        Forbid();
        if (!cache[textures].size) {
            cache[textures] = compiled;
            compiled.data = NULL;
        }
        image = cache[textures];
        Permit();
        FreeVec(compiled.data);
    }

    return nvidiaCreateProgram(card, surface, image.data, image.size);
}

void freeFixedShaders(void)
{
    for (unsigned i = 0; i < sizeof(cache) / sizeof(*cache); ++i) {
        FreeVec(cache[i].data);
        cache[i] = (struct ShaderImage){0};
    }
}
