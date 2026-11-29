/* kernel/timing/timer.c one halfword later, so timer_arm enters from the other fetch slot. The
 * timing test runs a kernel built with this object in place of the ordinary one. */
void timing_slot_pad(void)
{
}

#include "../../../kernel/timing/timer.c"
