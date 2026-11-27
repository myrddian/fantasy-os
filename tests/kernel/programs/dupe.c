#include <kernel.h>

/* Defines TaskYield, a name the kernel exports, and is linked with --export TaskYield, so TaskRun
 * refuses it with -2 and the console names the symbol (spec/abi/kernel-v1.md#programs). */

void TaskYield(void)
{
}

int main(void)
{
    return 0;
}
