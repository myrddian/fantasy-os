/* cc-bitmap.c's loop without the call, so the bench can subtract it. */
#include <stdint.h>

int _start(void)
{
    uint32_t i;

    for (i = COUNT; i != 0; i--) {
    }
    return 0;
}
