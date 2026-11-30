#include <stddef.h>
#include <proto/minigl.h>

/* 68k SDK ABI used by the clients that open minigl.library V29. */
_Static_assert(MINIGL_DISPATCH_ABI_VERSION == 5, "MiniGL V29 dispatch ABI");
_Static_assert(sizeof(MGLDispatchTable) == 840, "MiniGL V29 dispatch table size");
_Static_assert(offsetof(MGLDispatchTable, MGLCreateContextFromWindow) == 624, "window context vector");

int main(void)
{
    if (!MiniGLOpen()) {
        return 20;
    }

    MiniGLClose();
    return 0;
}
