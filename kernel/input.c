#include "input.h"
#include "graphics_lend.h"
#include "pipe.h"

/* Console input (spec/abi/kernel-v5.md#console-input): the input FIFO's routing and the reading
 * calls. The interrupt handler drains the FIFO into the queue of the shown console
 * (input_queue.c), which takes pointer events only once it has opted in with ConPointer, and
 * which wakes the console's foreground task if it waits in GetChar or GetEvent. The rescue key,
 * Ctrl+Alt+F1, is taken before any queue: it shows the system console. So is the hold key,
 * Ctrl+Alt+F12, while a borrower has a lent screen (graphics_hold.c). The reading calls and
 * TaskForeground act on the caller's console. GetEvent takes the next event of any kind, and
 * GetChar and KeyAvail drop the other events in front of the next character. Every operation
 * runs with interrupts off. */

#define FIFO_CAPACITY 32u
#define CODE_POINT_MASK 0x1FFFFFu
#define KEY_SCANCODE_MASK 0xFFFFu
#define KEY_PRESSED 0x10000u
#define SCANCODE_F1 58u /* the SDL scancodes */
#define SCANCODE_F12 69u
#define SCANCODE_LCTRL 224u
#define SCANCODE_LALT 226u
#define SCANCODE_RCTRL 228u
#define SCANCODE_RALT 230u
#define HELD_LCTRL 1u
#define HELD_LALT 2u
#define HELD_RCTRL 4u
#define HELD_RALT 8u
#define HELD_CTRL (HELD_LCTRL | HELD_RCTRL)
#define HELD_ALT (HELD_LALT | HELD_RALT)

#define TAKEN_F1 1u
#define TAKEN_F12 2u

static uint32_t held;  /* the Ctrl and Alt keys held down, from the FIFO's key events */
static uint32_t taken; /* F1 or F12 is down as a key the kernel took, so its release is taken too */

/* Enables the FIFO's interrupt and gives the system console an empty queue with no foreground
 * task. Boot calls it before interrupts are on. */
void input_init(void)
{
    input_queues_init();
    *CONS32_IRQ_ENABLE |= IRQ_INPUT;
}

static uint32_t held_bit(uint32_t scancode)
{
    switch (scancode) {
    case SCANCODE_LCTRL:
        return HELD_LCTRL;
    case SCANCODE_LALT:
        return HELD_LALT;
    case SCANCODE_RCTRL:
        return HELD_RCTRL;
    case SCANCODE_RALT:
        return HELD_RALT;
    default:
        return 0;
    }
}

/* Acts on a press of the key bit names with a Ctrl key and an Alt key down, and returns whether
 * the kernel takes it: the rescue key always, which shows the system console, and the hold key
 * while a borrower has a lent screen. */
static bool system_key(uint32_t bit)
{
    if (bit == TAKEN_F1) {
        vcon_show(vcon_get(VCON_SYSTEM));
        return true;
    }
    return graphics_hold_key();
}

/* Whether event belongs to a key the kernel takes, and so reaches no queue: such a press of F1 or
 * F12, and the release of that key. Keeps track of the Ctrl and Alt keys, whose own events are
 * queued as usual. */
static bool rescue(uint32_t event)
{
    uint32_t scancode = event & KEY_SCANCODE_MASK;
    bool pressed = (event & KEY_PRESSED) != 0;
    uint32_t bit;

    if ((event >> INPUT_EVENT_TYPE_SHIFT) != INPUT_EVENT_KEY) {
        return false;
    }
    bit = held_bit(scancode);
    if (bit != 0) {
        held = pressed ? held | bit : held & ~bit;
        return false;
    }
    bit = scancode == SCANCODE_F1 ? TAKEN_F1 : scancode == SCANCODE_F12 ? TAKEN_F12 : 0u;
    if (bit == 0) {
        return false;
    }
    if (pressed && (held & HELD_CTRL) != 0 && (held & HELD_ALT) != 0 && system_key(bit)) {
        taken |= bit;
        return true;
    }
    if (!pressed && (taken & bit) != 0) {
        taken &= ~bit;
        return true;
    }
    return false;
}

/* Routes one FIFO event: the kernel's keys' events are taken, and any other goes to the shown
 * console's queue. drain's step, which the tests also call. Called with the lock held. */
void input_queue_put(uint32_t event)
{
    if (!rescue(event)) {
        input_console_put(vcon_shown(), event);
    }
}

/* Moves the FIFO's events into the queues, at most one FIFO's worth, so the loop is bounded. */
static void drain(void)
{
    uint32_t n;

    for (n = 0; n < FIFO_CAPACITY && *CONS32_INPUT_COUNT != 0; n++) {
        input_queue_put(*CONS32_INPUT_POP);
    }
}

/* The FIFO interrupt, from the interrupt handler. A level source: acknowledging it while events
 * remain leaves it pending, so the handler runs again for the rest. */
void input_interrupt(void)
{
    drain();
    *CONS32_IRQ_ACK = IRQ_INPUT;
}

/* Routes the input of the caller's console to task id, a live task other than the idle task.
 * Returns 0, -4 for the idle task or an id out of range, or -1 for a free id. */
int32_t TaskForeground(int32_t id)
{
    if (id <= 0 || id >= (int32_t)TASK_CAPACITY) {
        return KERR_INVALID;
    }
    kernel_lock();
    if (kernel_task_table[id].state == TASK_FREE) {
        kernel_unlock();
        return KERR_NOT_FOUND;
    }
    input_set_foreground(vcon_caller()->id, id);
    kernel_unlock();
    return 0;
}

/* Blocks until the caller is its console's foreground task and the console's queue holds an
 * event, or a character when characters is set, and takes it. The caller's console is looked up
 * on every wake, as it may change. The idle task never blocks, so it gets -4. */
static int32_t next_event(bool characters)
{
    Task *self;
    int32_t id;
    int32_t console;
    uint32_t event;

    kernel_lock();
    self = sched_current();
    id = (int32_t)self->entry->id;
    if (id == 0) {
        kernel_unlock();
        return KERR_INVALID;
    }
    drain();
    for (;;) {
        console = vcon_caller()->id;
        if (input_ready(console, id, characters)) {
            break;
        }
        input_wait(id);
        self->entry->state = TASK_BLOCKED;
        Schedule();
    }
    event = input_take(console);
    kernel_unlock();
    return (int32_t)event;
}

/* The next character's code point. */
int32_t GetChar(void)
{
    if (PipeInput()) {
        return pipe_read();
    }
    int32_t event = next_event(true);

    return event < 0 ? event : (int32_t)((uint32_t)event & CODE_POINT_MASK);
}

/* The next key, character or, on a console that has opted in, pointer event, as the FIFO
 * word. */
int32_t GetEvent(void)
{
    if (PipeInput()) {
        int32_t byte = pipe_read();
        return byte < 0 ? byte : (INPUT_EVENT_CHARACTER << INPUT_EVENT_TYPE_SHIFT) | byte;
    }
    return next_event(false);
}

/* Whether GetChar would return at once. Like GetChar, it drops the other events in front of the
 * next character. */
bool KeyAvail(void)
{
    bool available;

    if (PipeInput()) {
        return pipe_ready();
    }
    kernel_lock();
    drain();
    available = input_ready(vcon_caller()->id, TaskId(), true);
    kernel_unlock();
    return available;
}

/* Whether GetEvent would return at once. Unlike KeyAvail it drops nothing, so a GetEvent reader
 * can poll without losing key events. */
bool EventAvail(void)
{
    bool available;

    if (PipeInput()) {
        return pipe_ready();
    }
    kernel_lock();
    drain();
    available = input_ready(vcon_caller()->id, TaskId(), false);
    kernel_unlock();
    return available;
}
