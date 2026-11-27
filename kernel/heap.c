#include "kernel.h"

#include <stdlib.h>

/* Task heaps (spec/abi/kernel-v1.md#task-heaps). A task spawned with heap pages owns one run of
 * pool pages, managed by the runtime's allocator as a heap instance of its own, and the run
 * returns to the pool when the task ends. The kernel's own tasks have no pages and allocate
 * from the system heap. The malloc, free, calloc and realloc exports are the heap_ calls here,
 * which work on the calling task's heap. A task's heap is used only by that task, so they take
 * no lock, but the system heap is shared and they lock it. */

/* Gives task a heap of pages pool pages, or none for 0, and places args in it, NULL for none.
 * Returns 0, or -3 when the pool has no such run or the arguments do not fit, having taken
 * nothing. Called with the lock held. */
int32_t heap_task_create(Task *task, uint32_t pages, const TaskArgs *args)
{
    uint32_t base = 0;

    if (pages != 0) {
        base = PagesAlloc(pages);
        if (base == 0) {
            return KERR_NO_SPACE;
        }
        cons32_heap_create(&task->heap, (void *)base, (void *)(base + pages * PAGE_SIZE));
    }
    task->heap_base = base;
    if (args_place(task, args) != 0) {
        if (base != 0) {
            PagesFree(base, pages);
        }
        task->heap_base = 0;
        return KERR_NO_SPACE;
    }
    return 0;
}

/* Returns task's pages to the pool. Called with the lock held. */
void heap_task_destroy(Task *task)
{
    if (task->heap_base != 0) {
        PagesFree(task->heap_base, task->entry->heap_pages);
        task->heap_base = 0;
    }
}

/* The calling task's heap, or NULL for the system heap. */
static Cons32Heap *own_heap(void)
{
    Task *task = sched_current();

    return task->heap_base != 0 ? &task->heap : NULL;
}

void *heap_malloc(size_t size)
{
    Cons32Heap *heap = own_heap();
    void *p;

    if (heap != NULL) {
        return cons32_heap_alloc(heap, size);
    }
    kernel_lock();
    p = malloc(size);
    kernel_unlock();
    return p;
}

void heap_free(void *ptr)
{
    Cons32Heap *heap = own_heap();

    if (heap != NULL) {
        cons32_heap_free(heap, ptr);
        return;
    }
    kernel_lock();
    free(ptr);
    kernel_unlock();
}

void *heap_calloc(size_t count, size_t size)
{
    Cons32Heap *heap = own_heap();
    void *p;

    if (heap != NULL) {
        return cons32_heap_calloc(heap, count, size);
    }
    kernel_lock();
    p = calloc(count, size);
    kernel_unlock();
    return p;
}

void *heap_realloc(void *ptr, size_t size)
{
    Cons32Heap *heap = own_heap();
    void *p;

    if (heap != NULL) {
        return cons32_heap_realloc(heap, ptr, size);
    }
    kernel_lock();
    p = realloc(ptr, size);
    kernel_unlock();
    return p;
}
