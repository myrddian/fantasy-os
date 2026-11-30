#include "../../../kernel/input.h"

/* The input FIFO's resume points (kernel/input_drain.c, precheck I3), on the real drain: the host
 * (tests/timing/input_flow_test.odin) pushes twelve character events into the FIFO when asked, more
 * than one handler's budget drains, and each check needs one resume point to bring the rest:
 *
 * - A: the task spins without a kernel call, so only the handlers' ends drain: all twelve arrive
 *   within a few ticks, and the FIFO's interrupt is unmasked again.
 * - B: the task sleeps, so the idle task's resume drains: all twelve are queued before the next
 *   tick, which the host checks as the tick starts (the task's own lock end would hide it), from
 *   the queue's count, whose address KernelMain gives it.
 * - C: the task makes kernel calls that take the lock and touch no input, so the lock's end
 *   drains: all twelve arrive before the next tick.
 *
 * Each also checks the order. KernelMain halts with 600D, or BAD0 plus the failed check. */

#define PHASE ((volatile uint32_t *)0x1100u)
#define REQUEST ((volatile uint32_t *)0x1104u)
#define COUNT_ADDRESS ((volatile uint32_t *)0x1110u)
#define REQUEST_TAG 0x1A5E0000u
#define EVENTS 12u
#define CHARACTER_A 0x07000061u
#define SPIN_LIMIT 50000000u
#define TICK_LIMIT 20u
#define PASSED 0x600Du
#define FAILED 0xBAD0u

static uint32_t ticks(void)
{
    return ((volatile uint32_t *)INFO_BLOCK_ADDRESS)[INFO_TICKS];
}

static void check(bool ok, uint32_t which)
{
    if (!ok) {
        kernel_halt(FAILED + which);
    }
}

/* Waits for a tick, then asks for the events and waits, interrupts on, until they are pushed. */
static uint32_t push(void)
{
    uint32_t now = ticks();

    while (ticks() == now) {
    }
    now = ticks();
    *REQUEST = REQUEST_TAG | EVENTS;
    while (*REQUEST != 0) {
    }
    return now;
}

static uint32_t queued(void)
{
    return input_pending(VCON_SYSTEM);
}

static bool in_order(void)
{
    for (uint32_t i = 0; i < EVENTS; i++) {
        if ((uint32_t)GetEvent() != CHARACTER_A + i) {
            return false;
        }
    }
    return !EventAvail() && (*CONS32_IRQ_ENABLE & IRQ_INPUT) != 0;
}

static void busy(void)
{
    uint32_t from = push();

    for (uint32_t i = 0; i < SPIN_LIMIT && queued() < EVENTS && ticks() - from < TICK_LIMIT; i++) {
    }
    check(queued() == EVENTS, 1);
    check(in_order(), 2);
}

static void sleeping(void)
{
    *PHASE = 2;
    push();
    TaskSleep(30);
    *PHASE = 0;
    check(queued() == EVENTS, 3);
    check(in_order(), 4);
}

static void calling(void)
{
    uint32_t from = push();

    for (uint32_t i = 0; i < 64u && queued() < EVENTS; i++) {
        TaskYield();
    }
    check(queued() == EVENTS && ticks() == from, 5);
    check(in_order(), 6);
}

void KernelMain(void)
{
    *COUNT_ADDRESS = (uint32_t)&input_console(VCON_SYSTEM)->count;
    check(TaskForeground(TaskId()) == 0, 0);
    busy();
    sleeping();
    calling();
    kernel_halt(PASSED);
}
