#include "../timing.h"

#define ARM_CORRECTION_BASE 19u

/* The caller holds IE off. The native CALL transfers into a fixed straight-line
 * sample and write path in RAM. Its far store is accepted 20 edges after the sample when
 * timer_arm starts in the even fetch slot (address bit 1 clear) and 21 in the odd one, with
 * its locals on the data stack (ADR 0034); tests/timing measures both. The correction is one
 * less, because the accepting edge also decrements the counter.
 * When there is no time for that path, use an immediate period-one expiry. */
void timer_arm(uint32_t deadline)
{
    uint32_t correction = ARM_CORRECTION_BASE + (((uint32_t)&timer_arm & 2u) >> 1);
    uint32_t saved = __builtin_rdctx(17);
    uint32_t delay = deadline - __builtin_rdctx(15);

    if ((int32_t)delay > (int32_t)correction) {
        *CONS32_TIMER_PERIOD(1) = delay - correction;
    } else {
        *CONS32_TIMER_PERIOD(1) = 1;
    }

    __builtin_wrctx(17, saved);
}
