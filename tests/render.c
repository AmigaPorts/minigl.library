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
            .surface = back, .width = WIDTH, .height = HEIGHT,
            .scissor_width = WIDTH, .scissor_height = HEIGHT,
            .scale = { WIDTH / 2, -HEIGHT / 2, 0.5f }, .translate = { WIDTH / 2, HEIGHT / 2, 0.5f }
        }
    };

    context.CurrentPrimitive = GL_BASE;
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
    if (!submitGeometry(&context, GL_TRIANGLES, NULL, 3, FALSE, batch, 3, draw, &surface)) {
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

    printf("MiniGL model/projection through G84 in P96 VRAM: %u of %u pixels differ\n", differences, WIDTH * HEIGHT);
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

    UBYTE* allocation = board->AllocCardMem(board, WIDTH * HEIGHT * 2 + 255, FALSE, FALSE, 0, NULL, RGBFB_NONE);
    if (!allocation) {
        return FALSE;
    }
    struct RenderInfo back = {
        .Memory = (APTR)(((ULONG)allocation + 255) & ~255UL), .BytesPerRow = WIDTH * 2, .RGBFormat = RGBFB_R5G6B5PC
    };
    BOOL passed = checkProjection(driver, board, &back);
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
