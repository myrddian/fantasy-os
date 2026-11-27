#include "kernel.h"

#include <stdlib.h>
#include <string.h>

/* Every function a program may call (spec/abi/kernel-v1.md#exports). At boot each entry gets a
 * shim, in this order, so entry i's shim is at 00002000 + 8i. One entry per line: the kernel
 * integration test counts the lines that open with `{ "`.
 *
 * The console calls hold interrupts off (console.c and console_api.c). malloc, free, realloc and
 * calloc use the calling task's heap (heap.c), exit is TaskExit and abort ends the caller with exit
 * code -1. __cc_libc_init, which every program object's __cc_entry calls, does nothing here: it is
 * for programs that do not link the C library, which defines it (spec/abi/kernel-v2.md#exports). */
static void libc_init_none(void)
{
}

const KExport kernel_exports[] = {
    { "memcpy", &memcpy },
    { "memmove", &memmove },
    { "memset", &memset },
    { "memcmp", &memcmp },
    { "strlen", &strlen },
    { "strcmp", &strcmp },
    { "strncmp", &strncmp },
    { "strchr", &strchr },
    { "Print", &console_print },
    { "cons32_print", &console_print },
    { "cons32_vprint", &console_vprint },
    { "cons32_putc", &console_putc },
    { "cons32_puts", &console_puts },
    { "cons32_set_attr", &console_set_attr },
    { "abs", &abs },
    { "malloc", &heap_malloc },
    { "free", &heap_free },
    { "realloc", &heap_realloc },
    { "calloc", &heap_calloc },
    { "exit", &TaskExit },
    { "abort", &task_abort },
    { "TaskSpawnFn", &TaskSpawnFn },
    { "TaskExit", &TaskExit },
    { "TaskKill", &TaskKill },
    { "TaskYield", &TaskYield },
    { "TaskSleep", &TaskSleep },
    { "TaskWait", &TaskWait },
    { "TaskId", &TaskId },
    { "TimeMs", &TimeMs },
    { "FileRead", &FileRead },
    { "FileWrite", &FileWrite },
    { "FileAppend", &FileAppend },
    { "FileDelete", &FileDelete },
    { "FileSize", &FileSize },
    { "DirMake", &DirMake },
    { "DirList", &DirList },
    { "DirChange", &DirChange },
    { "DirCurrent", &DirCurrent },
    { "TaskRun", &TaskRun },
    { "TaskInfo", &TaskInfo },
    { "TaskForeground", &TaskForeground },
    { "GetChar", &GetChar },
    { "KeyAvail", &KeyAvail },
    { "SymLookup", &SymLookup },
    { "SymName", &SymName },
    { "FileReadAt", &FileReadAt },
    { "SoundAcquire", &SoundAcquire },
    { "GraphicsAcquire", &GraphicsAcquire },
    { "FileStat", &FileStat },
    { "FileRename", &FileRename },
    { "TaskRunWith", &TaskRunWith },
    { "TaskArgv", &TaskArgv },
    { "GetEvent", &GetEvent },
    { "ConGoto", &ConGoto },
    { "ConClear", &ConClear },
    { "ConPutAt", &ConPutAt },
    { "ConSize", &ConSize },
    { "MemInfo", &MemInfo },
    { "TaskMem", &TaskMem },
    { "SessionPath", &SessionPath },
    { "EventAvail", &EventAvail },
    { "PagesTake", &PagesTake },
    { "PagesGive", &PagesGive },
    { "__cc_libc_init", &libc_init_none },
};

const uint32_t kernel_export_count = sizeof kernel_exports / sizeof kernel_exports[0];
