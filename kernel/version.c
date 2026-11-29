#include "kernel.h"
#include "kernel-version.h"

#define KERNEL_RELEASE "0.1.0"

const char *KernelRelease(void)
{
    return KERNEL_RELEASE "+" CONS32_BUILD_NUMBER;
}
