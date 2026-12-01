#pragma once

#include <mgl/gl.h>
#include <nvidia/draw.h>

/* Source indices address the current MiniGL vertex buffer. Positions are in
 * object space unless the frontend has already clipped this primitive. */
typedef BOOL (*SubmitTriangles)(APTR data, const struct G84ClipVertex* vertices, UWORD count);

void setClearRegion(struct G84DrawTarget* target, GLcontext context);
void setDrawRegion(struct G84DrawTarget* target, GLcontext context);
BOOL submitGeometry(GLcontext context, GLenum mode, const int* indices, int count, BOOL clip_space,
    struct G84ClipVertex* batch, UWORD capacity, SubmitTriangles submit, APTR data, struct G84TextureCoordinates* coords);
