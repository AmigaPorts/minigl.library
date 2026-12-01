/* SPDX-License-Identifier: MPL-2.0 */
#include "geometry.h"

#include <boardinfo.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/Picasso96.h>
#include <stdio.h>

struct Library* P96Base;

enum { WIDTH = 64, HEIGHT = 48 };

struct Surface {
    struct Library* driver;
    struct G84DrawTarget target;
};

static BOOL draw(APTR data, const struct G84ClipVertex* vertices, UWORD count)
{
    struct Surface* surface = data;
    return nvidiaDrawTriangles(surface->driver, &surface->target, vertices, count);
}

static BOOL checkProjection(struct Library* driver, struct BoardInfo* board, struct RenderInfo* back)
{
    static struct GLcontext_t context;
    MGLVertex vertices[3] = { 0 };
    struct G84ClipVertex batch[3];
    struct Surface surface = {
        .driver = driver,
        .target = {
            .surface = back, .width = WIDTH, .height = HEIGHT
        }
    };

    context.Scissor_State = GL_FALSE;
    context.CurrentPrimitive = GL_BASE;
    context.backend.height = HEIGHT;
    GLViewport(&context, 0, 0, WIDTH, HEIGHT);
    GLDepthRange(&context, 0.0, 1.0);
    setDrawRegion(&surface.target, &context);
    GLMatrixMode(&context, GL_MODELVIEW);
    GLLoadIdentity(&context);
    GLMatrixMode(&context, GL_PROJECTION);
    GLLoadIdentity(&context);
    GLScalef(&context, 2.0f, 1.0f, 1.0f);
    context.VertexBuffer = vertices;
    context.VertexBufferPointer = 3;
    context.VertexBufferSize = 3;
    context.ShadeModel = GL_SMOOTH;

    vertices[0].v.x = -1.0f;
    vertices[0].v.y = 1.0f;
    vertices[1].v.y = 1.0f;
    vertices[2].v.y = -1.0f;
    for (int i = 0; i < 3; ++i) {
        vertices[i].v.w = 1.0f;
        vertices[i].color.r = 1.0f;
        vertices[i].color.a = 1.0f;
    }

    board->FillRect(board, back, 0, 0, WIDTH, HEIGHT, 0, 255, back->RGBFormat);
    if (!submitGeometry(&context, GL_TRIANGLES, NULL, 3, FALSE, batch, 3, draw, &surface, NULL)) {
        return FALSE;
    }

    unsigned differences = 0;
    for (unsigned y = 0; y < HEIGHT; ++y) {
        const UWORD* row = (const UWORD*)((const UBYTE*)back->Memory + y * back->BytesPerRow);
        for (unsigned x = 0; x < WIDTH; ++x) {
            /* Test pixel centers against the projected triangle's diagonal. */
            BOOL red = x < WIDTH / 2 && (2 * x + WIDTH + 1) * HEIGHT > (2 * y + 1) * WIDTH;
            differences += __builtin_bswap16(row[x]) != (red ? 0xf800 : 0);
        }
    }

    printf("MiniGL projection on %s: %u of %u pixels differ\n", (char*)board->BoardName, differences, WIDTH * HEIGHT);
    if (differences) {
        return FALSE;
    }

    /* The viewport's left half uses x = [8, 24). Its lower half is below
     * the scissor. GL counts rows up from the bottom of the surface. */
    GLViewport(&context, 8, 4, WIDTH / 2, HEIGHT / 2);
    context.Scissor_State = GL_TRUE;
    context.ScissorBox[0] = -5;
    context.ScissorBox[1] = 16;
    context.ScissorBox[2] = 30;
    context.ScissorBox[3] = 100;
    setClearRegion(&surface.target, &context);
    if (surface.target.scissor_x != 0 || surface.target.scissor_y != 0 ||
        surface.target.scissor_width != 25 || surface.target.scissor_height != 32) {
        return FALSE;
    }

    setDrawRegion(&surface.target, &context);
    board->FillRect(board, back, 0, 0, WIDTH, HEIGHT, 0, 255, back->RGBFormat);
    if (!submitGeometry(&context, GL_TRIANGLES, NULL, 3, FALSE, batch, 3, draw, &surface, NULL)) {
        return FALSE;
    }
    for (int y = 0; y < HEIGHT; ++y) {
        const UWORD* row = (const UWORD*)((const UBYTE*)back->Memory + y * back->BytesPerRow);
        for (int x = 0; x < WIDTH; ++x) {
            int u = x - 8, v = y - 20;
            BOOL red = u >= 0 && u < 16 && v >= 0 && y < HEIGHT - 16 && (2 * u + 33) * 24 > (2 * v + 1) * 32;
            differences += __builtin_bswap16(row[x]) != (red ? 0xf800 : 0);
        }
    }
    printf("Offset viewport and bottom-origin scissor: %u of %u pixels differ\n", differences, WIDTH * HEIGHT);
    return differences == 0;
}

static BOOL checkScreen(struct Library* driver, struct Screen* screen)
{
    struct RenderInfo front = { 0 };
    struct BitMap* bitmap = screen->RastPort.BitMap;
    LONG lock = p96LockBitMap(bitmap, (UBYTE*)&front, sizeof(front));
    if (!lock) {
        return FALSE;
    }
    struct BoardInfo* board = nvidiaDrawingBoard(driver, &front);
    p96UnlockBitMap(bitmap, lock);
    if (!board) {
        return FALSE;
    }

    UBYTE* allocation = board->AllocCardMem(board, (WIDTH * 2 + 4) * HEIGHT + 257, FALSE, FALSE, 0, NULL, RGBFB_NONE);
    if (!allocation) {
        return FALSE;
    }
    struct RenderInfo back = {
        .Memory = (APTR)(((ULONG)allocation + 255) & ~255UL), .BytesPerRow = WIDTH * 2, .RGBFormat = RGBFB_R5G6B5PC
    };
    BOOL passed = checkProjection(driver, board, &back);
    if (passed) {
        back.Memory = (UBYTE*)back.Memory + 2;
        back.BytesPerRow += 4;
        passed = checkProjection(driver, board, &back);
    }
    board->FreeCardMem(board, allocation);
    return passed;
}

int main(void)
{
    struct Library* driver = OpenLibrary("nvidia.card", 1);
    P96Base = OpenLibrary("Picasso96API.library", 2);
    struct Screen* screen = LockPubScreen("Workbench");
    BOOL passed = nvidiaHasDrawingInterface(driver) && P96Base && screen && checkScreen(driver, screen);

    if (screen) {
        UnlockPubScreen(NULL, screen);
    }
    if (P96Base) {
        CloseLibrary(P96Base);
    }
    if (driver) {
        CloseLibrary(driver);
    }

    return passed ? 0 : 20;
}
