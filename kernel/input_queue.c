#include "input.h"

#include <string.h>

/* The consoles' input queues (spec/abi/kernel-v5.md#console-input). Each console has one queue of
 * event words, in the order they came, read only by the console's foreground task, and a home
 * task, which gets the foreground back when the foreground task ends. An event that finds the
 * queue full, or no foreground task, is dropped, so input never blocks anything. A change of a
 * console's foreground empties its queue: what was typed for one task never reaches another.
 * A task blocked in GetChar or GetEvent is marked reading, and an event for the console whose
 * foreground task it is wakes it. Pointer events are queued only on a console that has opted in
 * with ConPointer. A task started on a console with no foreground task takes it (input_adopt).
 * Called with the lock held. */

/* Indexed by console id - 1: each open console's input, NULL for a console that does not exist.
 * input_init gives the system console system_input at boot, and ConCreate gives each console it
 * makes the input it keeps beside its grid. */
#define MOVE_CHUNK 32u /* the event words a resize copies under one lock */

static ConsoleInput system_input;
static ConsoleInput *inputs[VCON_CAPACITY];
static bool reading[TASK_CAPACITY]; /* blocked in GetChar or GetEvent */

static ConsoleInput *input_of(int32_t console)
{
    return inputs[console - 1];
}

static uint32_t type_of(uint32_t event)
{
    return event >> INPUT_EVENT_TYPE_SHIFT;
}

/* Wakes task id if it waits for input, so that it looks at its console again. */
void input_wake(int32_t id)
{
    if (id != INPUT_NO_TASK && reading[id]) {
        reading[id] = false;
        sched_ready(task_get((uint32_t)id));
    }
}

/* Whether in's console takes events of type: key and character events, and pointer events once
 * it has opted in. */
static bool takes(const ConsoleInput *in, uint32_t type)
{
    if (type == INPUT_EVENT_KEY || type == INPUT_EVENT_CHARACTER) {
        return true;
    }
    return in->pointer && (type == INPUT_EVENT_POINTER_MOVE || type == INPUT_EVENT_POINTER_BUTTON);
}

/* Queues event on console, if the console takes its type, and wakes the console's foreground
 * task if it waits. An event is dropped when the console does not take it, the queue is full or
 * the console has no foreground task. Returns whether it was queued. */
bool input_console_put(int32_t console, uint32_t event)
{
    ConsoleInput *in = input_of(console);

    return in != NULL && takes(in, type_of(event)) && input_console_post(console, event);
}

/* Queues event, which the kernel itself makes, such as a resize event, on console whatever its
 * type, and wakes the console's foreground task if it waits. It is dropped when the queue is full
 * or the console has no foreground task. Returns whether it was queued. */
bool input_console_post(int32_t console, uint32_t event)
{
    ConsoleInput *in = input_of(console);

    if (in == NULL || in->foreground == INPUT_NO_TASK || in->count >= INPUT_QUEUE_SIZE) {
        return false;
    }
    in->events[(in->head + in->count) % INPUT_QUEUE_SIZE] = event;
    in->count++;
    in->posted++;
    input_wake(in->foreground);
    return true;
}

/* The first step of a resize's move of console's input to to, called without the lock: copies
 * the queue's words a chunk under the lock at a time, and returns the events posted so far. An
 * event posted after that lands where the copy may have passed already, so input_move_finish
 * copies those again. */
uint32_t input_move_prepare(int32_t console, ConsoleInput *to)
{
    uint32_t since;
    uint32_t i;

    kernel_lock();
    since = input_of(console)->posted;
    kernel_unlock();
    for (i = 0; i < INPUT_QUEUE_SIZE; i += MOVE_CHUNK) {
        kernel_lock();
        memcpy(&to->events[i], &input_of(console)->events[i], MOVE_CHUNK * sizeof(uint32_t));
        kernel_unlock();
    }
    return since;
}

/* The move's last step, in the resize's swap: copies the words of the events posted since since,
 * which end at the queue's end, at most a queue of them, and the rest of the input, and gives the
 * console to as its input. A take only moves head, and a change of foreground empties the queue,
 * so every event still queued is either one the first step copied or one copied here. */
void input_move_finish(int32_t console, ConsoleInput *to, uint32_t since)
{
    ConsoleInput *in = input_of(console);
    uint32_t end = in->head + in->count;
    uint32_t fresh = in->posted - since;
    uint32_t i;

    fresh = fresh < INPUT_QUEUE_SIZE ? fresh : INPUT_QUEUE_SIZE;
    for (i = 1; i <= fresh; i++) {
        uint32_t at = (end - i) % INPUT_QUEUE_SIZE; /* 2^32 is a multiple of the queue's size */

        to->events[at] = in->events[at];
    }
    to->head = in->head;
    to->count = in->count;
    to->foreground = in->foreground;
    to->home = in->home;
    to->pointer = in->pointer;
    to->posted = in->posted;
    inputs[console - 1] = to;
}

/* Gives console's input to task, or to no task for INPUT_NO_TASK, emptying the queue on a
 * change. */
void input_set_foreground(int32_t console, int32_t task)
{
    ConsoleInput *in = input_of(console);

    if (task != in->foreground) {
        in->foreground = task;
        in->head = 0;
        in->count = 0;
    }
}

/* Gives console's input to task, just started on it, if no task has it: task becomes the
 * foreground task, and the home task too when the console has none. */
void input_adopt(int32_t console, int32_t task)
{
    ConsoleInput *in = input_of(console);

    if (in->foreground == INPUT_NO_TASK) {
        if (in->home == INPUT_NO_TASK) {
            in->home = task;
        }
        input_set_foreground(console, task);
    }
}

/* Opts console in to pointer events, or out. */
void input_set_pointer(int32_t console, bool on)
{
    input_of(console)->pointer = on;
}

/* Gives console in as its input, with an empty queue, no foreground or home task and no pointer
 * events, as a new console has. */
void input_console_open(int32_t console, ConsoleInput *in)
{
    inputs[console - 1] = in;
    in->head = 0;
    in->count = 0;
    in->foreground = INPUT_NO_TASK;
    in->home = INPUT_NO_TASK;
    in->pointer = false;
    in->posted = 0;
}

/* Takes console's input away as the console is freed: events for it are dropped from now on. */
void input_console_close(int32_t console)
{
    inputs[console - 1] = NULL;
}

/* Gives the system console its input and leaves every other console none. Boot calls it before
 * interrupts are on. */
void input_queues_init(void)
{
    memset(inputs, 0, sizeof inputs);
    input_console_open(VCON_SYSTEM, &system_input);
}

/* The number of events in console's queue. */
uint32_t input_pending(int32_t console)
{
    return input_of(console)->count;
}

/* Whether task is console's foreground task and its queue holds an event, or a character when
 * characters is set. With characters set it drops the other events in front of the next
 * character, the kernel's resize and graphics events too, so the queue is then empty or starts
 * with one. */
bool input_ready(int32_t console, int32_t task, bool characters)
{
    ConsoleInput *in = input_of(console);

    if (in->foreground != task) {
        return false;
    }
    while (characters && in->count != 0 &&
           type_of(in->events[in->head]) != INPUT_EVENT_CHARACTER) {
        input_take(console);
    }
    return in->count != 0;
}

/* Takes the event at the front of console's queue, which holds one. */
uint32_t input_take(int32_t console)
{
    ConsoleInput *in = input_of(console);
    uint32_t event = in->events[in->head];

    in->head = (in->head + 1) % INPUT_QUEUE_SIZE;
    in->count--;
    return event;
}

/* Marks task as waiting for input, before it blocks. */
void input_wait(int32_t task)
{
    reading[task] = true;
}

/* Names task id, a session program KernelMain starts, as the home task of its console, and gives
 * it that console's foreground. */
void input_set_home(int32_t id)
{
    int32_t console;

    kernel_lock();
    console = vcon_of_task(task_get((uint32_t)id))->id;
    input_of(console)->home = id;
    input_set_foreground(console, id);
    kernel_unlock();
}

/* Called with the lock held when task ends: on every console whose foreground task it was, the
 * foreground returns to the console's home task, and it is no console's home task any more. */
void input_task_end(Task *task)
{
    int32_t id = (int32_t)task->entry->id;
    int32_t i;

    reading[id] = false;
    for (i = 0; i < VCON_CAPACITY; i++) {
        ConsoleInput *in = inputs[i];

        if (in == NULL) {
            continue;
        }
        if (in->home == id) {
            in->home = INPUT_NO_TASK;
        }
        if (in->foreground == id) {
            input_set_foreground(i + 1, in->home);
        }
    }
}
