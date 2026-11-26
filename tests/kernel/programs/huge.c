#include <stdint.h>

/* HUGE, for the session tests: its .bss is larger than the whole code area, so every TaskRun of
 * it fails with -3, as a run in a full system does. */

#define HUGE_BYTES 0x00400000u

static uint8_t huge[HUGE_BYTES];

int main(void)
{
    return huge[0];
}
