#include "kernel.h"

/* Console input (spec/abi/kernel-v1.md#console-input). Exactly one task, the foreground task,
 * receives key and character events. The interrupt handler drains the input FIFO into one queue
 * of event words that belongs to the foreground task, in the order they came, and wakes the task
 * if it waits in GetChar or GetEvent. GetEvent takes the next event of either kind, and GetChar
 * and KeyAvail drop the key events in front of the next character. An event that finds the queue
 * full, or no foreground task, is dropped, so input never blocks anything. A change of the
 * foreground empties the queue: what was typed for one task never reaches another. When the
 * foreground task ends, the foreground returns to the home task, the session, which KernelMain
 * names. Every operation runs with interrupts off. */

#define NO_TASK (-1)
#define BUFFER_SIZE 256u /* a desktop keystroke is 3 events, a shifted one 5 */
#define FIFO_CAPACITY 32u
#define EVENT_TYPE_SHIFT 24
#define EVENT_KEY 1u
#define EVENT_CHARACTER 7u
#define CODE_POINT_MASK 0x1FFFFFu

static uint32_t buffer[BUFFER_SIZE];
static uint32_t head;
static uint32_t count;
static int32_t foreground = NO_TASK;
static int32_t home = NO_TASK;
static bool reading[TASK_CAPACITY]; /* blocked in GetChar or GetEvent */

/* Enables the FIFO's interrupt. Boot calls it before interrupts are on. */
void input_init(void)
{
    *CONS32_IRQ_ENABLE |= IRQ_INPUT;
}

static uint32_t type_of(uint32_t event)
{
    return event >> EVENT_TYPE_SHIFT;
}

/* Queues a key or character event for the foreground task, and drops any other event, or any
 * event when the queue is full or there is no foreground task. drain's step, which the tests also
 * call. Called with the lock held. */
void input_queue_put(uint32_t event)
{
    uint32_t type = type_of(event);

    if ((type == EVENT_KEY || type == EVENT_CHARACTER) && foreground != NO_TASK &&
        count < BUFFER_SIZE) {
        buffer[(head + count) % BUFFER_SIZE] = event;
        count++;
    }
}

/* Moves the FIFO's events into the queue, at most one FIFO's worth, so the loop is bounded. */
static void drain(void)
{
    uint32_t n;

    for (n = 0; n < FIFO_CAPACITY && *CONS32_INPUT_COUNT != 0; n++) {
        input_queue_put(*CONS32_INPUT_POP);
    }
}

static uint32_t take(void)
{
    uint32_t event = buffer[head];

    head = (head + 1) % BUFFER_SIZE;
    count--;
    return event;
}

/* Drops the key events in front of the next character, so the queue is empty or starts with
 * one. */
static void skip_keys(void)
{
    while (count != 0 && type_of(buffer[head]) != EVENT_CHARACTER) {
        take();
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

/* Blocks until the caller is the foreground task and its queue holds an event, or a character
 * when characters is set, and takes it. The idle task never blocks, so it gets -4. */
static int32_t next_event(bool characters)
{
    Task *self;
    int32_t id;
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
        if (foreground == id && characters) {
            skip_keys();
        }
        if (foreground == id && count != 0) {
            break;
        }
        reading[id] = true;
        self->entry->state = TASK_BLOCKED;
        Schedule();
    }
    event = take();
    kernel_unlock();
    return (int32_t)event;
}

/* The next character's code point. */
int32_t GetChar(void)
{
    int32_t event = next_event(true);

    return event < 0 ? event : (int32_t)((uint32_t)event & CODE_POINT_MASK);
}

/* The next key or character event, as the FIFO word. */
int32_t GetEvent(void)
{
    return next_event(false);
}

/* Whether GetChar would return at once. Like GetChar, it drops the key events in front of the
 * next character. */
bool KeyAvail(void)
{
    bool available = false;

    kernel_lock();
    drain();
    if (foreground == TaskId()) {
        skip_keys();
        available = count != 0;
    }
    kernel_unlock();
    return available;
}

/* Whether GetEvent would return at once. Unlike KeyAvail it drops nothing, so a GetEvent reader
 * can poll without losing key events. */
bool EventAvail(void)
{
    bool available;

    kernel_lock();
    drain();
    available = foreground == TaskId() && count != 0;
    kernel_unlock();
    return available;
}
