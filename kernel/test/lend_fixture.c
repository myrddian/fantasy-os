#include "lend_fixture.h"

#include "../input.h"

#define KEY_PRESS 0x01010000u /* a key event, pressed, scancode in bits 15:0 */
#define KEY_RELEASE 0x01000000u
#define SCANCODE_LCTRL 224u
#define SCANCODE_LALT 226u
#define SCANCODE_F12 69u

int32_t lend_fx_own_console(void)
{
    int32_t id = ConCreate(0, 0);

    if (id <= VCON_SYSTEM) {
        return id;
    }
    kernel_lock();
    sched_current()->vcon = vcon_get(id);
    input_set_foreground(id, TaskId());
    kernel_unlock();
    return id;
}

int32_t lend_fx_spawn_on_console(void (*fn)(void), const char *name, int32_t priority)
{
    int32_t console = ConCreate(0, 0);
    int32_t id;

    if (console <= VCON_SYSTEM) {
        return console;
    }
    ConChildren(console);
    id = TaskSpawnFn(fn, name, priority, 1);
    ConChildren(0);
    return id;
}

uint32_t lend_fx_event(uint32_t ms)
{
    for (uint32_t waited = 0; waited <= ms; waited += 10) {
        while (EventAvail()) {
            uint32_t event = (uint32_t)GetEvent();

            if ((event >> INPUT_EVENT_TYPE_SHIFT) == INPUT_EVENT_GRAPHICS) {
                return event;
            }
        }
        TaskSleep(10);
    }
    return 0;
}

void lend_fx_hold_key(void)
{
    kernel_lock();
    input_queue_put(KEY_PRESS | SCANCODE_LCTRL);
    input_queue_put(KEY_PRESS | SCANCODE_LALT);
    input_queue_put(KEY_PRESS | SCANCODE_F12);
    input_queue_put(KEY_RELEASE | SCANCODE_F12);
    input_queue_put(KEY_RELEASE | SCANCODE_LALT);
    input_queue_put(KEY_RELEASE | SCANCODE_LCTRL);
    kernel_unlock();
}

uint32_t lend_fx_pool_used(void)
{
    uint32_t used;

    kernel_lock();
    used = memory_pages_used();
    kernel_unlock();
    return used;
}

bool lend_fx_wait(volatile int32_t *flag, uint32_t ms)
{
    for (uint32_t waited = 0; waited < ms && *flag == 0; waited += 10) {
        TaskSleep(10);
    }
    return *flag != 0;
}

void lend_fx_console_display(void)
{
    *CONS32_MODE = 1;
    *CONS32_VIDEO_RASTER = 0;
    *CONS32_PRESENT_CONTROL = 0;
    *CONS32_GLYPH_CONTROL = 0;
}

/* The Blitter v2 registers the release keeps, back at their reset values for the next test, and
 * the system console shown. */
void lend_fx_tidy(void)
{
    *CONS32_BLIT_MODE = 0;
    *CONS32_BLIT_END_XY = 0;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
    ConShow(VCON_SYSTEM);
}
