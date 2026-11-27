#include <stdlib.h>

#include "cons32.h"
#include "kernel.h"

/* The C library's start-up, heap and exit (spec/abi/elf-v1.md#the-c-library). It is linked into
 * each program, so the heap's state and code live in the program's own memory. Every program
 * object's __cc_entry calls __cc_libc_init before main. The heap is the runtime's buddy heap over
 * runs of pages that the kernel gives: the task's first run, then PagesTake runs, given back with
 * PagesGive. Misuse of the heap calls abort. A program's threads share its heap, so each heap
 * call holds the kernel's ProgramLock, which nests, around all of its work, the PagesTake and
 * PagesGive calls included (spec/abi/kernel-v2.md#program-lock). */

static Cons32Buddy heap;

/* The task's first heap run becomes the first arena. A task without one, which TaskMem reports
 * as base 0, starts with no arena, and its first request takes a run. */
void __cc_libc_init(void)
{
    KTaskMem mem;

    mem.heap_base = 0;
    mem.heap_pages = 0;
    if (TaskMem(TaskId(), &mem) != 0 || mem.heap_base == 0) {
        mem.heap_pages = 0;
    }
    cons32_buddy_create(&heap, (void *)mem.heap_base, mem.heap_pages, &PagesTake, &PagesGive);
    heap.bad = &abort;
}

void *malloc(size_t size)
{
    void *p;

    ProgramLock();
    p = cons32_buddy_alloc(&heap, size);
    ProgramUnlock();
    return p;
}

/* A misuse calls abort with the lock held, and the task ends holding it, which frees it. */
void free(void *ptr)
{
    ProgramLock();
    cons32_buddy_free(&heap, ptr);
    ProgramUnlock();
}

void *calloc(size_t count, size_t size)
{
    void *p;

    ProgramLock();
    p = cons32_buddy_calloc(&heap, count, size);
    ProgramUnlock();
    return p;
}

void *realloc(void *ptr, size_t size)
{
    void *p;

    ProgramLock();
    p = cons32_buddy_realloc(&heap, ptr, size);
    ProgramUnlock();
    return p;
}

void exit(int status)
{
    TaskExit(status);
}

/* The console is the kernel's: cons32_puts is its export. */
void abort(void)
{
    cons32_puts("abort\n");
    TaskExit(-1);
}

int abs(int x)
{
    return x < 0 ? -x : x;
}
