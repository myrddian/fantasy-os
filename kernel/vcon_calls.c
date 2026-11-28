#include "vcon.h"

#include "input.h"

#include <string.h>

/* The console calls (spec/abi/kernel-v5.md#the-console-calls) and the consoles' part in a task's
 * start and end. A console made by ConCreate belongs to the task that made it, which alone may
 * free, push to, show or opt in that console, or start tasks on it, and it is freed when that
 * task ends. The system console belongs to no task: any task may push to, show or opt in that
 * one, and it is never freed. A console's grid and its input are one run of pool pages that the
 * kernel takes for it and returns when it is freed: the grid first, then its ConsoleInput at the
 * next word. A freed console's tasks write and read the system console. */

/* The offset of a width x height console's input in its run: the grid's bytes, word-aligned. */
static uint32_t input_offset(int32_t width, int32_t height)
{
    return ((uint32_t)(width * height * VCON_CELL_BYTES) + 3u) & ~3u;
}

/* The pool pages of a width x height console, its grid and its input: 2 for 80 x 30, whose grid
 * leaves room for the input in its last page, and at most 5 for 128 x 64. */
static uint32_t console_pages(int32_t width, int32_t height)
{
    uint32_t bytes = input_offset(width, height) + (uint32_t)sizeof(ConsoleInput);

    return (bytes + PAGE_SIZE - 1u) / PAGE_SIZE;
}

/* Console id, for a call that changes it, in *out: 0, -4 for an id that names no console, or -1
 * when it is another task's. Called with the lock held. */
static int32_t changeable(int32_t id, VConsole **out)
{
    VConsole *c = vcon_get(id);

    if (c == NULL) {
        return KERR_INVALID;
    }
    if (id != VCON_SYSTEM && c->owner != (int32_t)sched_current()->entry->id) {
        return KERR_NOT_FOUND;
    }
    *out = c;
    return 0;
}

/* Frees console c, made by ConCreate: it stops being shown, its queue goes, every task on it moves
 * to the system console and is woken if it waits for input there, so it looks again, and its
 * run's pages return to the pool. Called with the lock held. */
static void vcon_free(VConsole *c)
{
    int32_t id = c->id;
    uint32_t pages = console_pages(c->width, c->height);
    uint32_t cells = (uint32_t)c->cells;
    uint32_t i;

    vcon_close(c);
    input_console_close(id);
    for (i = 0; i < TASK_CAPACITY; i++) {
        Task *t = task_get(i);

        if (t->children == id) {
            t->children = 0;
        }
        if (t->vcon == c) {
            t->vcon = vcon_get(VCON_SYSTEM);
            input_wake((int32_t)i);
        }
    }
    PagesFree(cells, pages);
}

/* Task, being started by starter, gets the console starter picked with ConChildren, or else
 * starter's own, and takes that console's input if no task has it. The system console's input
 * stays as KernelMain gives it. Called with the lock held. */
void vcon_task_start(Task *task, Task *starter)
{
    VConsole *c = starter->children != 0 ? vcon_get(starter->children) : starter->vcon;

    if (c == NULL) {
        c = vcon_get(VCON_SYSTEM);
    }
    task->vcon = c;
    task->children = 0;
    if (c->id != VCON_SYSTEM) {
        input_adopt(c->id, (int32_t)task->entry->id);
    }
}

/* Frees the consoles that task made. Called with the lock held as the task ends. */
void vcon_task_end(Task *task)
{
    int32_t self = (int32_t)task->entry->id;
    int32_t id;

    for (id = VCON_SYSTEM + 1; id <= VCON_CAPACITY; id++) {
        VConsole *c = vcon_get(id);

        if (c != NULL && c->owner == self) {
            vcon_free(c);
        }
    }
}

/* A new blank console of w x h cells, owned by the caller, with 0 for either taking the default,
 * 80 or 30. Returns its id, -4 for a size out of range, or -3 when all 64 consoles exist or the
 * pool has no run for its grid and input. */
int32_t ConCreate(int32_t w, int32_t h)
{
    uint32_t pages;
    uint32_t base;
    VConsole *c = NULL;
    int32_t id;

    w = w == 0 ? CONS32_TEXT_COLUMNS : w;
    h = h == 0 ? CONS32_TEXT_ROWS : h;
    if (w < 1 || w > VCON_MAX_COLUMNS || h < 1 || h > VCON_MAX_ROWS) {
        return KERR_INVALID;
    }
    pages = console_pages(w, h);
    kernel_lock();
    base = PagesAlloc(pages);
    c = base != 0 ? vcon_open(w, h, (uint8_t *)base) : NULL;
    if (c == NULL) {
        if (base != 0) {
            PagesFree(base, pages);
        }
        kernel_unlock();
        return KERR_NO_SPACE;
    }
    c->owner = (int32_t)sched_current()->entry->id;
    id = c->id;
    input_console_open(id, (ConsoleInput *)(base + input_offset(w, h)));
    kernel_unlock();
    return id;
}

/* Frees a console the caller made. Returns 0, -4 for the system console or an id that names no
 * console, or -1 for another task's. */
int32_t ConFree(int32_t id)
{
    VConsole *c = NULL;
    int32_t result = KERR_INVALID;

    kernel_lock();
    if (id != VCON_SYSTEM) {
        result = changeable(id, &c);
    }
    if (result == 0) {
        vcon_free(c);
    }
    kernel_unlock();
    return result;
}

/* Picks console id for the tasks the caller starts from now on, 0 for the caller's own. Returns
 * 0, -4 for an id that names no console, or -1 for another task's console that is not the
 * caller's own. */
int32_t ConChildren(int32_t id)
{
    Task *self;
    VConsole *c = NULL;
    int32_t result = 0;

    kernel_lock();
    self = sched_current();
    if (id != 0 && id != vcon_caller()->id) {
        result = changeable(id, &c);
    }
    if (result == 0) {
        self->children = id;
    }
    kernel_unlock();
    return result;
}

/* Copies console id's cells, row by row, each a CP437 byte and an attribute byte, into buf, up to
 * len bytes. Returns the grid's size in bytes, width x height x 2, or -4 for an id that names no
 * console or a buf whose bytes are not in RAM. */
int32_t ConCells(int32_t id, uint8_t *buf, uint32_t len)
{
    VConsole *c = NULL;
    uint32_t size;
    int32_t result = KERR_INVALID;

    kernel_lock();
    c = vcon_get(id);
    if (c != NULL) {
        size = (uint32_t)(c->width * c->height * VCON_CELL_BYTES);
        len = len < size ? len : size;
        if (fs_check_buffer(buf, len) == 0) {
            memcpy(buf, c->cells, len);
            result = (int32_t)size;
        }
    }
    kernel_unlock();
    return result;
}

/* Console id's change counter, which every write to it bumps, modulo 2^32, or 0 for an id that
 * names no console. */
uint32_t ConChanged(int32_t id)
{
    VConsole *c = NULL;
    uint32_t changes = 0;

    kernel_lock();
    c = vcon_get(id);
    if (c != NULL) {
        changes = c->changes;
    }
    kernel_unlock();
    return changes;
}

/* Queues event, an input FIFO word of a key, character or pointer type, on console id as the
 * FIFO would. Returns 0, -3 when it was dropped, -4 for another type or an id that names no
 * console, or -1 for another task's console. */
int32_t ConPush(int32_t id, uint32_t event)
{
    uint32_t type = event >> INPUT_EVENT_TYPE_SHIFT;
    VConsole *c = NULL;
    int32_t result = KERR_INVALID;

    if (type != INPUT_EVENT_KEY && type != INPUT_EVENT_CHARACTER &&
        type != INPUT_EVENT_POINTER_MOVE && type != INPUT_EVENT_POINTER_BUTTON) {
        return result;
    }
    kernel_lock();
    result = changeable(id, &c);
    if (result == 0 && !input_console_put(id, event)) {
        result = KERR_NO_SPACE;
    }
    kernel_unlock();
    return result;
}

/* Makes console id the shown one and repaints the screen from it. Returns 0, -4 for an id that
 * names no console, or -1 for another task's. */
int32_t ConShow(int32_t id)
{
    VConsole *c = NULL;
    int32_t result;

    kernel_lock();
    result = changeable(id, &c);
    if (result == 0) {
        vcon_show(c);
    }
    kernel_unlock();
    return result;
}

/* Opts console id in to pointer events when on is not 0, and out when it is. Returns 0, -4 for an
 * id that names no console, or -1 for another task's. */
int32_t ConPointer(int32_t id, int32_t on)
{
    VConsole *c = NULL;
    int32_t result;

    kernel_lock();
    result = changeable(id, &c);
    if (result == 0) {
        input_set_pointer(id, on != 0);
    }
    kernel_unlock();
    return result;
}
