#include "console_bench.h"

#include "../../kernel/vcon.h"

/* The console switching phases of the console benchmark (kernel-v6.md#console-switching), run
 * while the bench task owns graphics in raster 1. The host records each phase's clocks and its
 * longest span with interrupts off; nothing is checked.
 *
 * - 20: Ctrl+Alt+F1, pushed through the input routing as the input interrupt does: it keeps the
 *   owner's display, sets text mode and shows console 1.
 * - 21: Ctrl+Alt+F12, which gives the display back and shows the owner's console. */

#define KEY_PRESS 0x01010000u
#define KEY_RELEASE 0x01000000u
#define KEY_LCTRL 224u
#define KEY_LALT 226u
#define KEY_F1 58u
#define KEY_F12 69u

typedef int32_t (*AcquireFn)(void);

static void console_key(uint32_t scancode, uint32_t phase)
{
    bench_phase(phase);
    kernel_lock();
    input_queue_put(KEY_PRESS | KEY_LCTRL);
    input_queue_put(KEY_PRESS | KEY_LALT);
    input_queue_put(KEY_PRESS | scancode);
    input_queue_put(KEY_RELEASE | scancode);
    input_queue_put(KEY_RELEASE | KEY_LALT);
    input_queue_put(KEY_RELEASE | KEY_LCTRL);
    kernel_unlock();
    bench_phase(0);
    vcon_settle();
}

void bench_switch(void)
{
    AcquireFn acquire_fn = (AcquireFn)bench_export("GraphicsAcquire");

    if (acquire_fn == NULL || acquire_fn() != 0) {
        return;
    }
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    console_key(KEY_F1, 20);
    console_key(KEY_F12, 21);
}
