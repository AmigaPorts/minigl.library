#include "geometry.h"

#include <stdio.h>

struct Capture {
    struct G84ClipVertex vertices[6];
    UWORD count;
};

static BOOL capture(APTR data, const struct G84ClipVertex* vertices, UWORD count)
{
    struct Capture* result = data;
    if (result->count + count > 6) {
        return FALSE;
    }
    for (UWORD i = 0; i < count; ++i) {
        result->vertices[result->count++] = vertices[i];
    }

    return TRUE;
}

int main(void)
{
    static struct GLcontext_t context;
    MGLVertex vertices[4] = { 0 };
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

    puts("MiniGL matrices, homogeneous W, strip winding and flat quad colors passed.");
    return 0;
}
