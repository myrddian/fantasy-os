#include "../timing.h"

#define ARM_CORRECTION 45u

/* The caller holds IE off. The native CALL transfers into a fixed straight-line
 * sample and write path in RAM. Its exact acceptance offset is pinned in the edge test.
 * When there is no time for that path, use an immediate period-one expiry. */
void timer_arm(uint32_t deadline)
{
    uint32_t saved = __builtin_rdctx(17);
    uint32_t delay = deadline - __builtin_rdctx(15);

    if ((int32_t)delay > (int32_t)ARM_CORRECTION) {
        *CONS32_TIMER_PERIOD(1) = delay - ARM_CORRECTION;
    } else {
        *CONS32_TIMER_PERIOD(1) = 1;
    }

    __builtin_wrctx(17, saved);
}
