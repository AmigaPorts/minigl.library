/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

static int modeArg(const char* s, ULONG* mode)
{
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }
    unsigned digits = 0;
    ULONG value = 0;
    while (*s) {
        char c = *s++;
        unsigned nibble;
        if (c >= '0' && c <= '9') nibble = c - '0';
        else if (c >= 'a' && c <= 'f') nibble = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') nibble = c - 'A' + 10;
        else return 0;
        if (++digits > 8) return 0;
        value = (value << 4) | nibble;
    }
    *mode = value;
    return digits && value != (ULONG)INVALID_ID;
}

static BOOL matches(struct BitMap* bitmap, const struct Sample* checks, unsigned count)
{
    ULONG width = p96GetBitMapAttr(bitmap, P96BMA_WIDTH);
    ULONG height = p96GetBitMapAttr(bitmap, P96BMA_HEIGHT);
    struct RenderInfo ri = {0};
    LONG lock = p96LockBitMap(bitmap, (UBYTE*)&ri, sizeof(ri));
    if (!lock) {
        puts("Could not lock presented Picasso96 bitmap");
        return FALSE;
    }
    BOOL is565 = ri.RGBFormat == RGBFB_R5G6B5PC;
    BOOL ok = is565 || ri.RGBFormat == RGBFB_B8G8R8A8;
    unsigned cpp = is565 ? 2 : 4;
    if (!ok || !ri.Memory || (LONG)ri.BytesPerRow < (LONG)(width * cpp)) {
        p96UnlockBitMap(bitmap, lock);
        puts("Unexpected presented Picasso96 pixel format or pitch");
        return FALSE;
    }
    for (unsigned i = 0; i < count; ++i) {
        const struct Sample* p = &checks[i];
        ULONG x = ((2 * p->x + 1) * width) / (2 * TEST_WIDTH);
        ULONG y = ((2 * p->y + 1) * height) / (2 * TEST_HEIGHT);
        const UBYTE* pixel = (const UBYTE*)ri.Memory + (height - 1 - y) * ri.BytesPerRow + x * cpp;
        unsigned r = p->red, g = p->green, b = p->blue;
        unsigned got, expected;
        if (is565) {
            got = pixel[0] | ((unsigned)pixel[1] << 8);
            /* Check the three actual quantized channels. The two nearest
             * codes around the 50% blend accommodate truncation/rounding. */
            unsigned r5 = got >> 11, g6 = got >> 5 & 63, b5 = got & 31;
            expected = (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3);
            ok &= (r == 127 ? (r5 == 15 || r5 == 16) : r5 == (r >> 3)) &&
                (g == 128 ? (g6 == 31 || g6 == 32) : g6 == (g >> 2)) && b5 == (b >> 3);
        } else {
            got = (unsigned)pixel[2] << 16 | (unsigned)pixel[1] << 8 | pixel[0];
            expected = r << 16 | g << 8 | b;
            ok &= (r == 127 ? (pixel[2] == 127 || pixel[2] == 128) : pixel[2] == r) &&
                (g == 128 ? (pixel[1] == 127 || pixel[1] == 128) : pixel[1] == g) && pixel[0] == b;
        }
        printf("%s (%lu,%lu) %06x expected %06x\n", p->name, x, y, got, expected);
    }
    p96UnlockBitMap(bitmap, lock);
    return ok;
}

static BOOL frameResult(struct BitMap* bitmap, const struct Sample* samples, unsigned count)
{
    GLenum draw = glGetError();
    mglSwitchDisplay();
    GLenum swap = glGetError();
    glFinish();
    GLenum finish = glGetError();
    printf("GL draw/swap/finish %04x/%04x/%04x\n",draw,swap,finish);
    return !draw && !swap && !finish && matches(bitmap,samples,count);
}
