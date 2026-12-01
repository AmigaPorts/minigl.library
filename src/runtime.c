/* The Hyperion MiniGL Open Source License applies to this frontend. */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdint.h>
#include <stddef.h>

struct Allocation { ULONG size; };

void* malloc(size_t size)
{
    if (size > 0x7fffffffUL - sizeof(struct Allocation)) {
        return NULL;
    }
    struct Allocation* block = AllocVec(sizeof(*block) + size, MEMF_ANY);
    if (block) {
        block->size = size;
        return block + 1;
    }
    return NULL;
}

void free(void* ptr)
{
    if (ptr) {
        FreeVec((struct Allocation*)ptr - 1);
    }
}

void* realloc(void* ptr, size_t size)
{
    if (!size) {
        free(ptr);
        return NULL;
    }
    void* dest = malloc(size);
    if (dest && ptr) {
        ULONG old = ((struct Allocation*)ptr)[-1].size;
        CopyMem(ptr, dest, old < size ? old : size);
        free(ptr);
    }
    return dest;
}

void* memcpy(void* dest, const void* src, size_t size)
{
    CopyMem((APTR)src, dest, size);
    return dest;
}

void* memset(void* dest, int value, size_t size)
{
    UBYTE* out = dest;
    while (size--) {
        *out++ = value;
    }
    return dest;
}

/* The frontend uses stdio only for its public PPM screenshot writer. AmigaDOS
 * BPTR handles fit a pointer on the 68k ABI. */
void* fopen(const char* path, const char* mode)
{
    if (!mode || mode[0] != 'w') {
        return NULL;
    }
    return (void*)Open((STRPTR)path, MODE_NEWFILE);
}

size_t fwrite(const void* data, size_t size, size_t count, void* file)
{
    if (!size || size > INT32_MAX || count > INT32_MAX / size) {
        return 0;
    }
    LONG actual = Write((BPTR)file, (APTR)data, size * count);
    return actual > 0 ? (size_t)actual / size : 0;
}

int fclose(void* file)
{
    return Close((BPTR)file) ? 0 : -1;
}

struct Cleanup {
    struct Cleanup* previous;
    void (*call)(void);
};

static struct Cleanup* cleanups;

int atexit(void (*call)(void))
{
    struct Cleanup* item = AllocVec(sizeof(*item), MEMF_ANY);
    if (!item) {
        return -1;
    }
    item->call = call;
    item->previous = cleanups;
    cleanups = item;
    return 0;
}

void runCleanups(void)
{
    while (cleanups) {
        struct Cleanup* item = cleanups;
        cleanups = item->previous;
        void (*call)(void) = item->call;
        FreeVec(item);
        call();
    }
}

void* calloc(size_t count, size_t size)
{
    if (size && count > (size_t)-1 / size) {
        return NULL;
    }
    size_t bytes = count * size;
    void* memory = malloc(bytes);
    if (memory) {
        memset(memory, 0, bytes);
    }
    return memory;
}

#include <stdarg.h>

void kprintf(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    VFPrintf(Output(), (STRPTR)format, (APTR)args);
    va_end(args);
}

void exit(int status)
{
    runCleanups();
    Exit(status);
    __builtin_unreachable();
}
