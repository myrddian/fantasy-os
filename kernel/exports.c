#include "kernel.h"

#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* Every function a program may call (spec/abi/kernel-v1.md#exports). At boot each entry gets a
 * shim, in this order, so entry i's shim is at 00400000 + 8i. One entry per line: the kernel
 * integration test counts the lines that open with `{ "`.
 *
 * Until tasks exist, malloc, free, realloc and calloc use the system heap, and exit and abort
 * panic. */
const KExport kernel_exports[] = {
    { "memcpy", &memcpy },
    { "memmove", &memmove },
    { "memset", &memset },
    { "memcmp", &memcmp },
    { "strlen", &strlen },
    { "strcmp", &strcmp },
    { "strncmp", &strncmp },
    { "strchr", &strchr },
    { "Print", &Print },
    { "cons32_print", &cons32_print },
    { "cons32_vprint", &cons32_vprint },
    { "cons32_putc", &cons32_putc },
    { "cons32_puts", &cons32_puts },
    { "cons32_set_attr", &cons32_set_attr },
    { "abs", &abs },
    { "malloc", &malloc },
    { "free", &free },
    { "realloc", &realloc },
    { "calloc", &calloc },
    { "exit", &exit },
    { "abort", &abort },
};

const uint32_t kernel_export_count = sizeof kernel_exports / sizeof kernel_exports[0];
