#include "../timing.h"

#define ARM_CORRECTION_BASE 32u

/* The caller holds IE off. The native CALL transfers into a fixed straight-line
 * sample and write path in RAM. Its far store is accepted after 33 edges from a lower
 * slot entry or 35 from an upper slot entry (one LIT for the folded store address).
 * When there is no time for that path, use an immediate period-one expiry. */
void timer_arm(uint32_t deadline)
{
    uint32_t correction = ARM_CORRECTION_BASE + ((uint32_t)&timer_arm & 2u);
    uint32_t saved = __builtin_rdctx(17);
    uint32_t delay = deadline - __builtin_rdctx(15);

    if ((int32_t)delay > (int32_t)correction) {
        *CONS32_TIMER_PERIOD(1) = delay - correction;
    } else {
        *CONS32_TIMER_PERIOD(1) = 1;
    }

    __builtin_wrctx(17, saved);
}
