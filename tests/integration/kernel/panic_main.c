#include <stdint.h>

/* A KernelMain for kernel.sh: it frees the same page twice, and the second PagesFree panics. The
 * kernel's internal header is not on this file's include path, so it declares the pool calls. */

uint32_t PagesAlloc(uint32_t n);
void PagesFree(uint32_t base, uint32_t n);

void KernelMain(void)
{
    uint32_t page = PagesAlloc(1);

    PagesFree(page, 1);
    PagesFree(page, 1);
}
