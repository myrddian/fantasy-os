#include "kernel.h"

/* Console input (spec/abi/kernel-v1.md#console-input). Exactly one task, the foreground task,
 * receives characters. The interrupt handler drains the input FIFO into a buffer that belongs to
 * the foreground task and wakes it if it waits in GetChar. A character that finds the buffer
 * full, or no foreground task, is dropped, so input never blocks anything. A change of the
 * foreground empties the buffer: what was typed for one task never reaches another. When the
 * foreground task ends, the foreground returns to the home task, the shell, which KernelMain
 * names. Every operation runs with interrupts off. */

#define NO_TASK (-1)
#define BUFFER_SIZE 64u
#define FIFO_CAPACITY 32u
#define EVENT_TYPE_SHIFT 24
#define EVENT_KEY 1u
#define EVENT_CHARACTER 7u
#define CODE_POINT_MASK 0x1FFFFFu
#define KEY_PRESSED 0x10000u
#define KEY_SCANCODE_MASK 0xFFFFu
#define SCANCODE_RETURN 40u    /* SDL scancodes, as the desktop sends them */
#define SCANCODE_BACKSPACE 42u
#define SCANCODE_KP_ENTER 88u

static uint32_t buffer[BUFFER_SIZE];
static uint32_t head;
static uint32_t count;
static int32_t foreground = NO_TASK;
static int32_t home = NO_TASK;
static bool reading[TASK_CAPACITY]; /* blocked in GetChar */

/* Enables the FIFO's interrupt. Boot calls it before interrupts are on. */
void input_init(void)
{
    *CONS32_IRQ_ENABLE |= IRQ_INPUT;
}

/* The character an event carries, or -1. The desktop sends Enter and Backspace only as key
 * presses, so those two keys count as U+000A and U+0008. */
static int32_t character(uint32_t event)
{
    uint32_t type = event >> EVENT_TYPE_SHIFT;
    uint32_t scancode = event & KEY_SCANCODE_MASK;

    if (type == EVENT_CHARACTER) {
        return (int32_t)(event & CODE_POINT_MASK);
    }
    if (type != EVENT_KEY || (event & KEY_PRESSED) == 0) {
        return -1;
    }
    if (scancode == SCANCODE_RETURN || scancode == SCANCODE_KP_ENTER) {
        return '\n';
    }
    return scancode == SCANCODE_BACKSPACE ? '\b' : -1;
}

/* Moves the queued events into the buffer, at most one FIFO's worth, so the loop is bounded. */
static void drain(void)
{
    uint32_t n;

    for (n = 0; n < FIFO_CAPACITY && *CONS32_INPUT_COUNT != 0; n++) {
        int32_t c = character(*CONS32_INPUT_POP);

        if (c >= 0 && foreground != NO_TASK && count < BUFFER_SIZE) {
            buffer[(head + count) % BUFFER_SIZE] = (uint32_t)c;
            count++;
        }
    }
}

/* The FIFO interrupt, from the interrupt handler. A level source: acknowledging it while events
 * remain leaves it pending, so the handler runs again for the rest. */
void input_interrupt(void)
{
    drain();
    *CONS32_IRQ_ACK = IRQ_INPUT;
    if (count != 0 && foreground != NO_TASK && reading[foreground]) {
        reading[foreground] = false;
        sched_ready(task_get((uint32_t)foreground));
    }
}

static void set_foreground(int32_t id)
{
    if (id != foreground) {
        foreground = id;
        head = 0;
        count = 0;
    }
}

/* Names the task that gets the foreground back when the foreground task ends, and gives it the
 * foreground. KernelMain calls it for each shell it starts. */
void input_set_home(int32_t id)
{
    kernel_lock();
    home = id;
    set_foreground(id);
    kernel_unlock();
}

/* Called with the lock held when task ends. */
void input_task_end(Task *task)
{
    int32_t id = (int32_t)task->entry->id;

    reading[id] = false;
    if (id == home) {
        home = NO_TASK;
    }
    if (id == foreground) {
        set_foreground(home);
    }
}

/* Routes input to task id, a live task other than the idle task. Returns 0, -4 for the idle task
 * or an id out of range, or -1 for a free id. */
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
    set_foreground(id);
    kernel_unlock();
    return 0;
}

/* Blocks until the caller is the foreground task and a character is waiting, then returns it.
 * The idle task never blocks, so it gets -4. */
int32_t GetChar(void)
{
    Task *self;
    int32_t id;
    int32_t c;

    kernel_lock();
    self = sched_current();
    id = (int32_t)self->entry->id;
    if (id == 0) {
        kernel_unlock();
        return KERR_INVALID;
    }
    drain();
    while (foreground != id || count == 0) {
        reading[id] = true;
        self->entry->state = TASK_BLOCKED;
        Schedule();
    }
    c = (int32_t)buffer[head];
    head = (head + 1) % BUFFER_SIZE;
    count--;
    kernel_unlock();
    return c;
}

/* Whether GetChar would return at once. */
bool KeyAvail(void)
{
    bool available;

    kernel_lock();
    drain();
    available = foreground == TaskId() && count != 0;
    kernel_unlock();
    return available;
}
