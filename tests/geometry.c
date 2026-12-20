#include "geometry.h"

#include <stdio.h>

struct Capture {
    struct G84ClipVertex vertices[6];
    struct G84TextureCoordinates coords[6];
    const struct G84TextureCoordinates* batch_coords;
    UWORD count;
};

static BOOL capture(APTR data, const struct G84ClipVertex* vertices, UWORD count)
{
    struct Capture* result = data;
    if (result->count + count > 6) {
        return FALSE;
    }
    for (UWORD i = 0; i < count; ++i) {
        if (result->batch_coords) {
            result->coords[result->count] = result->batch_coords[i];
        }
        result->vertices[result->count++] = vertices[i];
    }

    return TRUE;
}

int main(void)
{
    static struct GLcontext_t context;
    MGLVertex vertices[33] = { 0 };
    struct G84ClipVertex batch[3];
    struct Capture result = { 0 };
    const int order[] = { 0, 1, 2, 2, 1, 3 };

    context.CurrentPrimitive = GL_BASE;
    GLMatrixMode(&context, GL_MODELVIEW);
    GLLoadIdentity(&context);
    GLMatrixMode(&context, GL_PROJECTION);
    GLLoadIdentity(&context);
    GLScalef(&context, 2.0f, 3.0f, 4.0f);
    context.VertexBuffer = vertices;
    context.VertexBufferPointer = 4;
    context.VertexBufferSize = 4;
    context.ShadeModel = GL_SMOOTH;

    for (int i = 0; i < 4; ++i) {
        vertices[i].v.x = i;
        vertices[i].v.y = i;
        vertices[i].v.z = i;
        vertices[i].v.w = i + 1;
        vertices[i].color.a = 1.0f;
        vertices[i].color.r = i / 3.0f;
    }
    if (!submitGeometry(&context, GL_TRIANGLE_STRIP, NULL, 4, FALSE, batch, 3, capture, &result, NULL)
        || result.count != 6) {
        return 20;
    }
    for (int i = 0; i < 6; ++i) {
        const struct G84ClipVertex* out = &result.vertices[i];
        int n = order[i];
        if (out->x != 2 * n || out->y != 3 * n || out->z != 4 * n || out->w != n + 1
            || out->rgba != (0xff000000UL | (ULONG)n * 85)) {
            printf("Unexpected projected vertex %d: %g %g %g %g, RGBA %08lx\n", i, out->x, out->y, out->z, out->w, out->rgba);
            return 20;
        }
    }

    struct G84TextureCoordinates coords[3];
    const int indexed[] = { 0, 1, 2, 1, 32, 0 };
    context.VertexBufferPointer = 33;
    vertices[32] = vertices[3];
    vertices[32].v.u1 = 0.75f;
    vertices[0].v.u1 = 0.25f;
    result.count = 0;
    result.batch_coords = coords;

    if (!submitGeometry(&context, GL_TRIANGLES, indexed, 6, FALSE, batch, 3, capture, &result, coords)
        || result.count != 6 || result.vertices[3].x != 2.0f || result.vertices[4].x != 6.0f
        || result.vertices[4].rgba != 0xff0000ffUL || result.coords[4].s1 != 0.75f
        || result.vertices[5].x != 0.0f || result.vertices[5].rgba != 0xff000000UL
        || result.coords[5].s1 != 0.25f) {
        return 20;
    }

    /* A strip starting at an odd base must restart its winding. Check both
     * quad diagonals and truncation of incomplete primitives as well. */
    static const struct {
        GLenum mode;
        UWORD expected[12];
    } cases[] = {
        { GL_TRIANGLE_STRIP, { 3, 4, 5, 5, 4, 6, 5, 6, 7, 7, 6, 8 } },
        { GL_TRIANGLE_FAN, { 3, 4, 5, 3, 5, 6, 3, 6, 7, 3, 7, 8 } },
        { GL_POLYGON, { 3, 4, 5, 3, 5, 6, 3, 6, 7, 3, 7, 8 } },
        { GL_QUADS, { 3, 4, 5, 3, 5, 6, 7, 8, 9, 7, 9, 10 } },
        { GL_QUAD_STRIP, { 3, 4, 6, 3, 6, 5, 5, 6, 8, 5, 8, 7 } }
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
        UWORD elements[13] = {0};
        unsigned n = cases[i].mode == GL_QUADS ? 9 : cases[i].mode == GL_QUAD_STRIP ? 7 : 6;
        if (buildTriangleIndices(cases[i].mode, 3, n, elements) != 12 || elements[12]) {
            return 20;
        }
        for (unsigned j = 0; j < 12; ++j) {
            if (elements[j] != cases[i].expected[j]) {
                return 20;
            }
        }
    }

    result.batch_coords = NULL;
    context.ShadeModel = GL_FLAT;
    vertices[2].bx = 9.0f;
    const int reversed[] = { 3, 2, 1, 0 };
    result.count = 0;
    if (!submitGeometry(&context, GL_QUADS, reversed, 4, TRUE, batch, 3, capture, &result, NULL)
        || result.count != 6 || result.vertices[1].x != 9.0f) {
        return 20;
    }
    for (int i = 0; i < 6; ++i) {
        if (result.vertices[i].rgba != 0xff000000UL) {
            return 20;
        }
    }

    const int invalid[] = { 3, 2, 0, -1 };
    result.count = 0;
    if (submitGeometry(&context, GL_TRIANGLE_STRIP, invalid, 4, TRUE, batch, 3, capture, &result, NULL) || result.count) {
        return 20;
    }

    MGLNormal normals[2] = { { .z = 1.0f }, { .x = 1.0f } };
    context.NormalBuffer = normals;
    context.NormalBufferPointer = 1;
    context.ShadeModel = GL_SMOOTH;
    context.TextureGenS_State = context.TextureGenT_State = GL_TRUE;
    context.TexGenModeS = GL_SPHERE_MAP;
    context.TexGenModeT = 0x2402;
    result.batch_coords = coords;
    for (int i = 0; i < 4; ++i) {
        vertices[i].v.x = 1.0f;
        vertices[i].v.y = 0.0f;
        vertices[i].v.z = 0.0f;
        vertices[i].v.w = 1.0f;
        vertices[i].normal = i % 2;
    }
    if (!submitGeometry(&context, GL_TRIANGLE_STRIP, NULL, 4, FALSE, batch, 3, capture, &result, coords)
        || result.count != 6 || result.coords[0].s1 != 0.25f) {
        return 20;
    }
    for (int i = 0; i < 6; ++i) {
        GLfloat expected = order[i] % 2 ? 0.146447f : 0.853553f;
        if (__builtin_fabsf(result.coords[i].s0 - expected) > 0.00001f || result.coords[i].t0 != 0.5f) {
            return 20;
        }
    }

    struct G84ClipVertex compact[4];
    struct G84TextureCoordinates uv[4];
    transformVertices(&context, 4, compact, uv);
    for (unsigned i = 0; i < 6; ++i) {
        unsigned n = order[i];
        if (compact[n].x != result.vertices[i].x || compact[n].rgba != result.vertices[i].rgba ||
            uv[n].s0 != result.coords[i].s0 || uv[n].t0 != result.coords[i].t0) {
            return 20;
        }
    }

    GLMatrixMode(&context, GL_MODELVIEW);
    GLTranslatef(&context, 0.0f, 2.0f, 0.0f);
    context.TexGenModeS = GL_OBJECT_LINEAR;
    context.ObjectPlaneS[0] = 0.25f;
    context.TexGenModeT = GL_EYE_LINEAR;
    context.EyePlaneT[1] = 0.5f;
    result.count = 0;
    if (!submitGeometry(&context, GL_TRIANGLES, order, 6, FALSE, batch, 3, capture, &result, coords)
        || result.count != 6 || result.coords[4].s0 != 0.25f || result.coords[4].t0 != 1.0f) {
        return 20;
    }
    puts("Shared strip, fan, polygon and quad indices passed.");
    puts("Sphere mapping and object and eye linear coordinates passed.");
    puts("MiniGL matrices, homogeneous W, strip winding, indexed triangles and flat quad colors passed.");
    return 0;
}
