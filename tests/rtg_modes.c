/* SPDX-License-Identifier: MPL-2.0 */
#include <graphics/displayinfo.h>
#include <proto/exec.h>
#include <proto/Picasso96.h>
#include <proto/minigl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *P96Base;
static ULONG wanted, included, excluded;
static ULONG total, own, other, forbidden, invalid;
static BOOL checkExcluded, found;

static BOOL modeArg(const char *text, ULONG *id)
{
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text += 2;
    size_t digits = strspn(text, "0123456789ABCDEFabcdef");
    if (!digits || digits > 8 || text[digits]) return FALSE;
    *id = strtoul(text, NULL, 16);
    return *id != (ULONG)INVALID_ID && p96GetModeIDAttr(*id, P96IDA_ISP96);
}

static GLboolean inspectMode(MGLScreenMode *mode)
{
    ULONG id = mode->id;
    ++total;
    if (!p96GetModeIDAttr(id, P96IDA_ISP96)) {
        ++invalid;
        return GL_FALSE;
    }
    ULONG board = p96GetModeIDAttr(id, P96IDA_BOARDNUMBER);
    RGBFTYPE format = p96GetModeIDAttr(id, P96IDA_RGBFORMAT);
    if ((format != RGBFB_R5G6B5PC && format != RGBFB_B8G8R8A8) ||
        (ULONG)mode->width != p96GetModeIDAttr(id, P96IDA_WIDTH) ||
        (ULONG)mode->height != p96GetModeIDAttr(id, P96IDA_HEIGHT) ||
        (ULONG)mode->bit_depth != p96GetModeIDAttr(id, P96IDA_DEPTH)) ++invalid;
    if (board == included) ++own;
    else if (checkExcluded && board == excluded) ++forbidden;
    else ++other;
    if (id == wanted) found = TRUE;
    return GL_FALSE;
}

static ULONG describe(ULONG id)
{
    const char *name = (const char *)p96GetModeIDAttr(id, P96IDA_BOARDNAME);
    ULONG board = p96GetModeIDAttr(id, P96IDA_BOARDNUMBER);
    printf("Mode %08lx board %lu (%s), P96 format %lu\n", id, board,
        name ? name : "unnamed", p96GetModeIDAttr(id, P96IDA_RGBFORMAT));
    return board;
}

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {
        puts("Usage: MiniGLModes <expected mode ID> [mode ID of board to exclude]");
        return 20;
    }

    P96Base = OpenLibrary("Picasso96API.library", 2);
    if (!P96Base) return 20;
    LONG rc = 20;
    ULONG excludedMode = INVALID_ID;
    if (!modeArg(argv[1], &wanted) || (argc == 3 && !modeArg(argv[2], &excludedMode))) {
        puts("A supplied ID is not a Picasso96 mode");
        goto done;
    }
    included = describe(wanted);
    if (argc == 3) {
        excluded = describe(excludedMode);
        if (excluded == included) {
            puts("Both IDs belong to the same board");
            goto done;
        }
        checkExcluded = TRUE;
    }
    if (MiniGLOpen()) {
        ULONG result = mglGetSupportedScreenModes(inspectMode);
        printf("Listed %lu; expected board %lu; excluded board %lu; other boards %lu; invalid %lu; requested mode %s\n",
            total, own, forbidden, other, invalid, found ? "present" : "absent");
        if (found && own && !invalid && !forbidden && result == MGL_SM_BESTMODE) rc = 0;
        MiniGLClose();
    }
done:
    CloseLibrary(P96Base);
    return rc;
}
