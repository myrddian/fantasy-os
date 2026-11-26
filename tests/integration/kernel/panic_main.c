#include <stdint.h>

/* A KernelMain for kernel.sh: it calls abort through its shim, which panics until tasks exist.
 * The kernel's internal header is not on this file's include path, so it declares SymLookup. */

typedef void (*VoidFn)(void);

uint32_t SymLookup(uint8_t *name);

void KernelMain(void)
{
    VoidFn abort_shim = (VoidFn)SymLookup((uint8_t *)"abort");

    abort_shim();
}
