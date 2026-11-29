#include "input.h"
#include "console_switch.h"
#include "pipe.h"

/* Console input (spec/abi/kernel-v5.md#console-input): the input FIFO's routing and the reading
 * calls. The interrupt handler drains the FIFO into the queue of the shown console
 * (input_queue.c), which takes pointer events only once it has opted in with ConPointer, and
 * which wakes the console's foreground task if it waits in GetChar or GetEvent. The console keys,
 * Ctrl+Alt+F1 to F9 and, with a graphics owner, Ctrl+Alt+F12, are taken before any queue
 * (console_switch.c): F1 shows the system console, as the rescue key always did. The reading
 * calls and TaskForeground act on the caller's console. GetEvent takes the next event of any kind,
 * and GetChar and KeyAvail drop the other events in front of the next character. Every operation
 * runs with interrupts off. */

#define FIFO_CAPACITY 32u
#define DRAIN_STEP 4u /* events a drain moves at most: about 750 clocks each, under the lock */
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

static uint32_t held;  /* the Ctrl and Alt keys held down, from the FIFO's key events */
static bool paused;    /* a drain left events in the FIFO, so its interrupt is masked */
static uint32_t taken; /* bit n: F1 + n is down as a key the kernel took, so its release is too */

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

/* The bit of function key scancode in taken, F1 to F12, or 0 for any other key. */
static uint32_t function_bit(uint32_t scancode)
{
    if (scancode < SCANCODE_F1 || scancode > SCANCODE_F12) {
        return 0;
    }
    return 1u << (scancode - SCANCODE_F1);
}

/* Whether event belongs to a key the kernel takes, and so reaches no queue: a press of a console
 * key with a Ctrl key and an Alt key down, and the release of that key. Keeps track of the Ctrl
 * and Alt keys, whose own events are queued as usual. */
static bool kernel_key(uint32_t event)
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
    bit = function_bit(scancode);
    if (bit == 0) {
        return false;
    }
    if (pressed && (held & HELD_CTRL) != 0 && (held & HELD_ALT) != 0 &&
        console_switch_key(scancode)) {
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
    if (!kernel_key(event)) {
        input_console_put(console_switch_input(), event);
    }
}

/* Moves up to DRAIN_STEP of the FIFO's events into the queues, in order. The FIFO is a level
 * source, and IRET sets IE before its boundary check, so a handler that left events behind would
 * be entered again before one instruction ran with interrupts on (native-v2): its drains would be
 * one span. So while events remain the source is masked (paused), which lets interrupts be on
 * between two drains, and a drain that empties the FIFO unmasks it. Called with the lock held. */
static void drain(void)
{
    uint32_t n;

    for (n = 0; n < DRAIN_STEP && *CONS32_INPUT_COUNT != 0; n++) {
        input_queue_put(*CONS32_INPUT_POP);
    }
    if (*CONS32_INPUT_COUNT != 0) {
        *CONS32_IRQ_ENABLE &= ~IRQ_INPUT;
        paused = true;
    } else if (paused) {
        *CONS32_IRQ_ENABLE |= IRQ_INPUT;
        paused = false;
    }
}

/* The FIFO interrupt, from the interrupt handler. */
void input_interrupt(void)
{
    drain();
    *CONS32_IRQ_ACK = IRQ_INPUT;
}

/* Unmasks the FIFO's interrupt after a drain paused it, from the timer tick and the idle task,
 * both of which run after interrupts were on: the next drain is served as the handler or the
 * lock ends. Returns whether it did. Called with the lock held. */
bool input_resume(void)
{
    if (!paused) {
        return false;
    }
    *CONS32_IRQ_ENABLE |= IRQ_INPUT;
    paused = false;
    return true;
}

/* Drains the FIFO for a reading call until the caller's console has what it asks for or the FIFO
 * is empty, a drain at a time with an interrupt window between (kernel_window). A FIFO's worth of
 * drains bounds the loop. Returns whether the console is ready. */
static bool drain_ready(int32_t task, bool characters)
{
    uint32_t step;

    for (step = 0; step <= FIFO_CAPACITY / DRAIN_STEP; step++) {
        drain();
        if (input_ready(vcon_caller()->id, task, characters)) {
            return true;
        }
        if (*CONS32_INPUT_COUNT == 0) {
            return false;
        }
        kernel_window();
    }
    return false;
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
    drain_ready(id, characters);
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
    available = drain_ready(TaskId(), true);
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
    available = drain_ready(TaskId(), false);
    kernel_unlock();
    return available;
}
