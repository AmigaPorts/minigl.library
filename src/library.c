/* MiniGL Resident. The Hyperion MiniGL Open Source License applies. */
#include "fixed_shader.h"

#include <dos/dosextens.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <exec/resident.h>
#include <proto/exec.h>
#include <proto/dos.h>

#define MINIGL_LIBRARY_BUILD 1
#include <libraries/minigl_dispatch.h>

struct MiniGLBase {
    struct Library library;
    BPTR segment;
};

extern const MGLDispatchTable MiniGLDispatchTable;
extern void runCleanups(void);
static const char libraryName[] = "minigl.library";
static const char libraryID[] = VERSION_STRING;
struct ExecBase* SysBase;
struct DosLibrary* DOSBase;
GLcontext mini_CurrentContext;

LONG __attribute__((used, section(".text.entry"))) doNotExecute(void)
{
    return -1;
}

extern BOOL MiniGL_OpenMathLibrary(void);
extern void MiniGL_CloseMathLibrary(void);

static BPTR expungeLibrary(struct MiniGLBase* base asm("a6"))
{
    if (base->library.lib_OpenCnt) {
        base->library.lib_Flags |= LIBF_DELEXP;
        return 0;
    }

    BPTR segment = base->segment;
    Remove(&base->library.lib_Node);
    freeFixedShaders();
    MiniGL_CloseMathLibrary();
    CloseLibrary((struct Library*)DOSBase);
    FreeMem((UBYTE*)base - base->library.lib_NegSize, base->library.lib_NegSize + base->library.lib_PosSize);
    return segment;
}

static struct MiniGLBase* openLibrary(struct MiniGLBase* base asm("a6"))
{
    if (!base->library.lib_OpenCnt && !MGLInit()) {
        return NULL;
    }
    ++base->library.lib_OpenCnt;
    base->library.lib_Flags &= ~LIBF_DELEXP;
    return base;
}

static BPTR closeLibrary(struct MiniGLBase* base asm("a6"))
{
    if (--base->library.lib_OpenCnt == 0) {
        runCleanups();
        if (mini_CurrentContext) {
            MGLDeleteContext(mini_CurrentContext);
        }
        MGLTerm();
        if (base->library.lib_Flags & LIBF_DELEXP) {
            return expungeLibrary(base);
        }
    }
    return 0;
}

static ULONG reserved(void)
{
    return 0;
}

static const MGLDispatchTable* getDispatch(void)
{
    return &MiniGLDispatchTable;
}

static struct MiniGLBase* initLibrary(struct MiniGLBase* base asm("d0"), BPTR segment asm("a0"), struct ExecBase* sys asm("a6"))
{
    SysBase = sys;
    DOSBase = (struct DosLibrary*)OpenLibrary("dos.library", 37);
    if (!DOSBase || !MiniGL_OpenMathLibrary()) {
        if (DOSBase) {
            CloseLibrary((struct Library*)DOSBase);
        }
        return NULL;
    }

    base->library.lib_Node.ln_Type = NT_LIBRARY;
    base->library.lib_Node.ln_Name = (char*)libraryName;
    base->library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    base->library.lib_Version = 29;
    base->library.lib_Revision = MINIGL_REVISION;
    base->library.lib_IdString = (char*)libraryID + 6;
    base->segment = segment;
    return base;
}

static const APTR vectors[] = { openLibrary, closeLibrary, expungeLibrary, reserved, getDispatch, (APTR)-1 };
static const ULONG initTable[] = { sizeof(struct MiniGLBase), (ULONG)vectors, 0, (ULONG)initLibrary };
const struct Resident resident __attribute__((used, aligned(2))) = {
    RTC_MATCHWORD, (struct Resident*)&resident, (APTR)(&resident + 1), RTF_AUTOINIT, 29, NT_LIBRARY,
    0, (APTR)libraryName, (APTR)(libraryID + 6), (APTR)initTable
};
