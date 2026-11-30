/* The Hyperion MiniGL Open Source License applies to this frontend. */

#include "geometry.h"

extern void m_CombineMatrices(GLcontext context);

struct TriangleBatch {
    GLcontext context;
    const int* indices;
    BOOL clip_space;
    struct G84ClipVertex* vertices;
    UWORD count;
    UWORD capacity;
    SubmitTriangles submit;
    APTR data;
};

static ULONG channel(GLfloat value)
{
    if (!(value > 0.0f)) {
        return 0;
    }
    if (value >= 1.0f) {
        return 255;
    }

    return (ULONG)(value * 255.0f + 0.5f);
}

static ULONG packColor(const MGLColor* color)
{
    return channel(color->r) | channel(color->g) << 8 | channel(color->b) << 16 | channel(color->a) << 24;
}

static const MGLVertex* getVertex(const struct TriangleBatch* batch, int index)
{
    return &batch->context->VertexBuffer[batch->indices ? batch->indices[index] : index];
}

static void transformVertex(const struct TriangleBatch* batch, struct G84ClipVertex* out, const MGLVertex* in)
{
    if (batch->clip_space) {
        out->x = in->bx;
        out->y = in->by;
        out->z = in->bz;
        out->w = in->bw;
        return;
    }

    const GLfloat* m = batch->context->CombinedMatrix.v;
    GLfloat x = in->v.x;
    GLfloat y = in->v.y;
    GLfloat z = in->v.z;
    GLfloat w = in->v.w;

    out->x = m[OF_11] * x + m[OF_12] * y + m[OF_13] * z + m[OF_14] * w;
    out->y = m[OF_21] * x + m[OF_22] * y + m[OF_23] * z + m[OF_24] * w;
    out->z = m[OF_31] * x + m[OF_32] * y + m[OF_33] * z + m[OF_34] * w;
    out->w = m[OF_41] * x + m[OF_42] * y + m[OF_43] * z + m[OF_44] * w;
}

static BOOL appendTriangle(struct TriangleBatch* batch, int a, int b, int c, int provoking)
{
    if (batch->capacity - batch->count < 3) {
        if (!batch->submit(batch->data, batch->vertices, batch->count)) {
            return FALSE;
        }
        batch->count = 0;
    }

    const int indices[] = { a, b, c };
    BOOL flat = batch->context->ShadeModel == GL_FLAT;
    ULONG color = flat ? packColor(&getVertex(batch, provoking)->color) : 0;

    for (int i = 0; i < 3; ++i) {
        const MGLVertex* in = getVertex(batch, indices[i]);
        struct G84ClipVertex* out = &batch->vertices[batch->count++];

        transformVertex(batch, out, in);
        out->rgba = flat ? color : packColor(&in->color);
    }

    return TRUE;
}

BOOL submitGeometry(GLcontext context, GLenum mode, const int* indices, int count, BOOL clip_space,
    struct G84ClipVertex* batch, UWORD capacity, SubmitTriangles submit, APTR data)
{
    if (!context || !batch || capacity < 3 || !submit || count < 0) {
        return FALSE;
    }

    GLuint available = clip_space ? context->VertexBufferSize : context->VertexBufferPointer;
    if ((count && !context->VertexBuffer) || (!indices && (GLuint)count > available)) {
        return FALSE;
    }
    if (indices) {
        for (int i = 0; i < count; ++i) {
            if ((GLuint)indices[i] >= available) {
                return FALSE;
            }
        }
    }

    struct TriangleBatch stream = { context, indices, clip_space, batch, 0, capacity, submit, data };
    if (!clip_space && !context->CombinedValid) {
        m_CombineMatrices(context);
    }

    switch (mode) {
    case GL_TRIANGLES:
        for (int i = 2; i < count; i += 3) {
            if (!appendTriangle(&stream, i - 2, i - 1, i, i)) {
                return FALSE;
            }
        }
        break;
    case GL_TRIANGLE_STRIP:
        for (int i = 2; i < count; ++i) {
            int odd = i & 1;
            if (!appendTriangle(&stream, i - 2 + odd, i - 1 - odd, i, i)) {
                return FALSE;
            }
        }
        break;
    case GL_TRIANGLE_FAN:
    case GL_POLYGON:
        for (int i = 2; i < count; ++i) {
            if (!appendTriangle(&stream, 0, i - 1, i, mode == GL_POLYGON ? 0 : i)) {
                return FALSE;
            }
        }
        break;
    case GL_QUADS:
    case GL_QUAD_STRIP:
        for (int i = 3; i < count; i += mode == GL_QUADS ? 4 : 2) {
            int c = mode == GL_QUADS ? i - 1 : i;
            int d = mode == GL_QUADS ? i : i - 1;
            if (!appendTriangle(&stream, i - 3, i - 2, c, i) || !appendTriangle(&stream, i - 3, c, d, i)) {
                return FALSE;
            }
        }
        break;
    default:
        return FALSE;
    }

    return stream.count == 0 || submit(stream.data, stream.vertices, stream.count);
}
