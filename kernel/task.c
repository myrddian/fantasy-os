#include "kernel.h"
#include "seq_internal.h"
#include "timing.h"
#include "vcon.h"

#include <string.h>

/* Tasks (spec/abi/kernel-v1.md#tasks-and-time): the task table, the control blocks, spawn, exit,
 * kill and wait. Task i has control block i, table entry i and stack slot i. Task 0 is the idle
 * task, which boot becomes. The table is kept live: every change of a task's state is made in
 * its entry. An ended task's entry is free but keeps its name and exit code until its id is
 * used again, and ids are handed out in turn, so a waiter that comes late still finds the code. */

#define IDLE_ID 0
#define KERNEL_ID 1 /* the task boot spawns to run KernelMain */
#define NO_TASK (-1)

KTaskEntry kernel_task_table[TASK_CAPACITY];

static Task tasks[TASK_CAPACITY];
static uint32_t last_id;

static void set_name(KTaskEntry *entry, const char *name)
{
    size_t length = strlen(name);

    if (length >= TASK_NAME_SIZE) {
        length = TASK_NAME_SIZE - 1;
    }
    memset(entry->name, 0, TASK_NAME_SIZE);
    memcpy(entry->name, name, length);
}

/* Every entry starts free, with the exit code -1 that TaskWait reports for an unused id, and
 * every task in the root directory. Boot becomes task 0. */
void task_init(void)
{
    uint32_t i;

    memset(kernel_task_table, 0, sizeof kernel_task_table);
    memset(tasks, 0, sizeof tasks);
    for (i = 0; i < TASK_CAPACITY; i++) {
        kernel_task_table[i].id = i;
        kernel_task_table[i].exit_code = KERR_NOT_FOUND;
        tasks[i].entry = &kernel_task_table[i];
        tasks[i].waiting_for = NO_TASK;
        tasks[i].cwd[0] = '/';
        tasks[i].owner = &tasks[i];
        tasks[i].vcon = vcon_get(VCON_SYSTEM);
    }
    kernel_task_table[IDLE_ID].state = TASK_RUNNING;
    kernel_task_table[IDLE_ID].priority = TASK_BACKGROUND;
    kernel_task_table[IDLE_ID].exit_code = 0;
    set_name(&kernel_task_table[IDLE_ID], "idle");
    sched_init(&tasks[IDLE_ID]);
}

/* The next free id after the last one handed out, or -1. */
static int32_t free_id(void)
{
    uint32_t step;

    for (step = 1; step <= TASK_CAPACITY; step++) {
        uint32_t id = (last_id + step) % TASK_CAPACITY;

        if (id != IDLE_ID && kernel_task_table[id].state == TASK_FREE) {
            return (int32_t)id;
        }
    }
    return NO_TASK;
}

static void fill_entry(KTaskEntry *entry, const char *name, int32_t priority, uint32_t heap_pages,
                       uint32_t start)
{
    set_name(entry, name);
    entry->priority = (uint32_t)priority;
    entry->heap_pages = heap_pages;
    entry->entry = start;
    entry->exit_code = 0;
    entry->parent = (int32_t)sched_current()->entry->id;
    memset(entry->reserved, 0, sizeof entry->reserved);
}

/* Takes an id, a heap and a slot for a task that will run start on its own stack slot with
 * interrupts on, and fills its entry, but leaves it off the ready queues until task_start, so the
 * caller can finish setting it up first. entry is the address the table shows and start reads.
 * heap_pages of 0 gives no heap of its own: the task allocates from the system heap, as the
 * kernel's own tasks do. args, NULL for none, go into a run of their own (args.c). A task whose
 * entry lies in a program's code block is a thread of that program, which owns its page runs
 * (heap.c) and ends it (unload.c); any other task owns its own, and load.c makes a new program
 * its own owner. Returns the
 * id, -4 for a bad argument, -7 when 64 tasks exist or -3 when the pool has no run of heap_pages
 * pages or none for the arguments, and changes nothing on failure. Called with the lock held,
 * which the caller keeps until task_start. */
int32_t task_prepare(void (*start)(void), uint32_t entry, const char *name, int32_t priority,
                     uint32_t heap_pages, const TaskArgs *args, Task **out)
{
    Task *task;
    int32_t id;

    if (start == NULL || name == NULL || priority < 0 || priority >= (int32_t)TASK_PRIORITIES) {
        return KERR_INVALID;
    }
    id = free_id();
    if (id == NO_TASK) {
        return KERR_TOO_MANY;
    }
    task = &tasks[id];
    task->owner = task_owner_of(entry, task);
    if (heap_task_create(task, heap_pages, args) != 0) {
        return KERR_NO_SPACE;
    }
    fill_entry(task->entry, name, priority, heap_pages, entry);
    task->depth = 0;
    task->program_depth = 0;
    task->pair_base = 0;
    task->waiting_for = NO_TASK;
    task->code_block = 0;
    task->code_pages = 0;
    task->text_bytes = 0;
    trap_task_release(task);
    memcpy(task->cwd, sched_current()->cwd, DIR_PATH_MAX);
    vcon_task_start(task, sched_current());
    slots_fresh_context((uint32_t)id, start, 1, task->context);
    last_id = (uint32_t)id;
    *out = task;
    return id;
}

/* Makes a prepared task ready. One that outranks the caller runs at once. */
void task_start(Task *task)
{
    sched_ready(task);
    sched_preempt();
}

/* A ready task, with task_prepare's arguments and results. */
int32_t task_create(void (*start)(void), uint32_t entry, const char *name, int32_t priority,
                    uint32_t heap_pages)
{
    Task *task;
    int32_t id;

    kernel_lock();
    id = task_prepare(start, entry, name, priority, heap_pages, NULL, &task);
    if (id >= 0) {
        task_start(task);
    }
    kernel_unlock();
    return id;
}

/* The start of every task made by TaskSpawnFn: it calls the function, then exits with 0. */
static void run_function(void)
{
    void (*fn)(void) = (void (*)(void))sched_current()->entry->entry;

    fn();
    TaskExit(0);
}

/* A task that runs fn, with task_create's heap_pages and results. A shim is resolved under the
 * same lock as the task is made, so its program cannot end in between and leave a stale target:
 * a withdrawn shim stays the entry, and the task reaches WithdrawnSymbol. */
int32_t task_spawn(void (*fn)(void), const char *name, int32_t priority, uint32_t heap_pages)
{
    int32_t id;

    if (fn == NULL) {
        return KERR_INVALID;
    }
    kernel_lock();
    id = task_create(&run_function, task_entry_of((uint32_t)fn), name, priority, heap_pages);
    kernel_unlock();
    return id;
}

/* A heap_pages of 0 means DEFAULT_HEAP_PAGES. */
int32_t TaskSpawnFn(void (*fn)(void), const char *name, int32_t priority, uint32_t heap_pages)
{
    return task_spawn(fn, name, priority, heap_pages == 0 ? DEFAULT_HEAP_PAGES : heap_pages);
}

static void wake_waiters(int32_t id, int32_t code)
{
    uint32_t i;

    for (i = 0; i < TASK_CAPACITY; i++) {
        Task *task = &tasks[i];

        if (task->entry->state == TASK_BLOCKED && task->waiting_for == id) {
            task->waiting_for = NO_TASK;
            task->wait_result = code;
            sched_ready(task);
        }
    }
}

/* Task id's control block, for the loader's sweep of a program's threads. */
Task *task_get(uint32_t id)
{
    return &tasks[id];
}

/* Ends task with code without switching: it leaves the scheduler, its program is unloaded (which
 * may end its threads the same way, or hand its block and runs to one in a file call), its pages
 * return to the pool, it gives up the file system lock if it holds it, the consoles it made are
 * freed, it gives up the foreground if it has it, its entry is freed and its waiters wake.
 * Called with the lock held. */
void task_release(Task *task, int32_t code)
{
    KTaskEntry *entry = task->entry;

    if (task == &tasks[IDLE_ID]) {
        Panic("the idle task ended");
    }
    sched_remove(task);
#if __CONS32_PROFILE__
    alarm_task_end(task);
    event_task_end(task);
    seq_task_end(task);
    disk_file_task_end(task);
#endif
    trap_task_release(task);
    pair_task_release(task);
    sound_task_end(task);
    graphics_task_end(task);
    load_task_end(task);
    heap_task_destroy(task);
    fs_task_end(task);
    vcon_task_end(task);
    input_task_end(task);
    entry->state = TASK_FREE;
    entry->heap_pages = 0;
    task_disown(task);
    entry->exit_code = code;
    task->waiting_for = NO_TASK;
    wake_waiters((int32_t)entry->id, code);
}

/* Ends task with code. If that ended the running task, which may also be one of the program's
 * threads that killed it, it switches away for good. Called with the lock held. */
void task_end(Task *task, int32_t code)
{
    task_release(task, code);
    if (sched_current()->entry->state == TASK_FREE) {
        sched_leave();
    }
    sched_preempt();
}

void TaskExit(int32_t code)
{
    kernel_lock();
    task_end(sched_current(), code);
}

/* Whether task id is the kernel task, the one boot spawned to run KernelMain, which restarts
 * the shell. Once it has ended, a later task that takes its id is an ordinary task. */
static bool is_kernel_task(int32_t id)
{
    return id == KERNEL_ID && kernel_task_table[id].entry == (uint32_t)&KernelMain;
}

/* Ends task id with exit code -1. Returns 0, -4 for the idle task or the kernel task, or -1 for
 * an id that is out of range or free. Killing the caller does not return. A task inside a file
 * call ends when the call completes (fs.c). */
int32_t TaskKill(int32_t id)
{
    if (id == IDLE_ID) {
        return KERR_INVALID;
    }
    if (id < 0 || id >= (int32_t)TASK_CAPACITY) {
        return KERR_NOT_FOUND;
    }
    kernel_lock();
    if (kernel_task_table[id].state == TASK_FREE) {
        kernel_unlock();
        return KERR_NOT_FOUND;
    }
    if (is_kernel_task(id)) {
        kernel_unlock();
        return KERR_INVALID;
    }
    if (!fs_defer_kill(&tasks[id])) {
        task_end(&tasks[id], -1);
    }
    kernel_unlock();
    return 0;
}

/* Blocks until task id ends and returns its exit code. A free id gives the exit code its last
 * task left, -1 if none. Waiting for the idle task, for the caller or for an id out of range
 * returns -4, and so does a wait by the idle task, which must never block. */
int32_t TaskWait(int32_t id)
{
    Task *self;
    int32_t code;

    kernel_lock();
    self = sched_current();
    if (id <= IDLE_ID || id >= (int32_t)TASK_CAPACITY || id == (int32_t)self->entry->id ||
        self->entry->id == IDLE_ID) {
        kernel_unlock();
        return KERR_INVALID;
    }
    if (kernel_task_table[id].state == TASK_FREE) {
        code = kernel_task_table[id].exit_code;
    } else {
        self->waiting_for = id;
        self->entry->state = TASK_BLOCKED;
        Schedule();
        code = self->wait_result;
    }
    kernel_unlock();
    return code;
}

int32_t TaskId(void)
{
    return (int32_t)sched_current()->entry->id;
}
