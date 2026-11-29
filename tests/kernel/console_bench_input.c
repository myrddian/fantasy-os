#include "console_bench.h"

#include "../../kernel/vcon.h"

/* The input phases of the console benchmark (ruling G1-R28): real events in the input FIFO, which
 * the host pushes when the guest asks (tools/consolebench), drained by the input interrupt and the
 * reading calls a step at a time, with a timer tick landed on purpose as the chained-span phases
 * of console_bench_chain.c land it. The host records each phase's longest span with interrupts
 * off; nothing is checked.
 *
 * - 37: a full FIFO, 32 character events, which the bench task, its console's foreground, reads
 *   with GetEvent.
 * - 38: Ctrl+Alt+F(n), its six events in the FIFO at once, with no graphics owner, n alternating
 *   between the system console and another, so the tick after the burst shows a different
 *   console, and the tick after that finishes the one it replaced.
 * - 39: the same while text is shown over the bench task's graphics. */

#define INPUT_COUNT ((volatile uint32_t *)0x1104u)
#define INPUT_LIST ((volatile uint32_t *)0x1108u)
#define INPUT_TAG 0x1A5E0000u /* marks the count as a request (tools/consolebench) */

#define FIFO_EVENTS 32u
#define FULL_SPAN 40000u  /* a full FIFO's drains take about 25,000 clocks */
#define FULL_STEP 1000u
#define BURST_SPAN 8000u  /* a burst's two drains take about 4,500 */
#define BURST_STEP 250u
#define REARM_MARGIN 2000u
#define FIRST_POINT 100u
#define SHOW_WAIT_MS 40u /* the ticks that show the console and finish the old one */

#define CHARACTER_A 0x07000061u
#define KEY_PRESS 0x01010000u
#define KEY_RELEASE 0x01000000u
#define KEY_LCTRL 224u
#define KEY_LALT 226u
#define KEY_F1 58u

static uint32_t events[FIFO_EVENTS];

/* Waits, interrupts on, until the next tick is clocks away. */
static void tick_in(uint32_t clocks)
{
    while (*CONS32_TIMER_REMAINING(0) <= clocks + REARM_MARGIN) {
    }
    while (*CONS32_TIMER_REMAINING(0) > clocks) {
    }
}

/* Asks the host to push the first count of events into the FIFO, which it does before the next
 * edge. */
static void push(uint32_t count)
{
    *INPUT_LIST = (uint32_t)events;
    *INPUT_COUNT = INPUT_TAG | count;
    while (*INPUT_COUNT != 0) {
    }
}

/* Takes what reached the bench task's console, outside the phases. */
static void empty_queue(void)
{
    while (EventAvail()) {
        GetEvent();
    }
}

static void bench_full_fifo(void)
{
    for (uint32_t i = 0; i < FIFO_EVENTS; i++) {
        events[i] = CHARACTER_A + i % 26u;
    }
    for (uint32_t at = FIRST_POINT; at < FULL_SPAN; at += FULL_STEP) {
        bench_phase(37);
        tick_in(at);
        push(FIFO_EVENTS);
        for (uint32_t i = 0; i < FIFO_EVENTS; i++) {
            GetEvent();
        }
        bench_phase(0);
        empty_queue();
    }
}

/* Ctrl+Alt+F(id)'s six events, as one burst. */
static void key_events(int32_t id)
{
    uint32_t f = KEY_F1 + (uint32_t)id - 1u;

    events[0] = KEY_PRESS | KEY_LCTRL;
    events[1] = KEY_PRESS | KEY_LALT;
    events[2] = KEY_PRESS | f;
    events[3] = KEY_RELEASE | f;
    events[4] = KEY_RELEASE | KEY_LALT;
    events[5] = KEY_RELEASE | KEY_LCTRL;
}

/* One burst phase: a burst for each tick point, the key showing other and the system console in
 * turn. The bench task sleeps through the drains and the ticks. */
static void bursts(uint32_t phase, int32_t other)
{
    uint32_t i = 0;

    for (uint32_t at = FIRST_POINT; at < BURST_SPAN; at += BURST_STEP, i++) {
        key_events(i % 2u == 0 ? other : 1);
        bench_phase(phase);
        tick_in(at);
        push(6);
        TaskSleep(SHOW_WAIT_MS);
        bench_phase(0);
        vcon_settle();
        empty_queue();
    }
    if (vcon_shown() != 1) {
        key_events(1);
        push(6);
        TaskSleep(SHOW_WAIT_MS);
        vcon_settle();
        empty_queue();
    }
}

static void burst_phase(uint32_t phase)
{
    int32_t other = ConCreate(0, 0);

    if (other > 0 && other <= 9) {
        bursts(phase, other);
    }
    if (other > 0) {
        ConFree(other);
    }
}

/* Phases 37 and 38, with no graphics owner, on the system console, shown. */
void bench_input_text_only(void)
{
    TaskForeground(TaskId());
    empty_queue();
    bench_full_fifo();
    burst_phase(38);
}

/* Phase 39, while text is shown over the bench task's graphics. */
void bench_input_graphics(void)
{
    burst_phase(39);
}
