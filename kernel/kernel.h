/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_INTERNAL_H
#define CONS32_KERNEL_INTERNAL_H

/* Declarations shared by the kernel's own files. Programs include <kernel.h> instead. */

#include <kernel.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

#define KERNEL_VERSION 2u

/* The memory map (spec/abi/kernel-v2.md#memory-map). The null page, the info block and the shim
 * block are fixed at the bottom of RAM. The page pool runs from POOL_START to the kernel, which the
 * boot stage placed below the stack slots at the top of RAM. */
#define NULL_PAGE_WORDS 1024u
#define INFO_BLOCK_ADDRESS 0x00001000u
#define SHIM_BLOCK_START 0x00002000u
#define POOL_START 0x00004000u
#define POOL_END ((uint32_t)__kernel_start)
#define PAGE_SIZE 4096u
#define POOL_PAGE_CAPACITY 65536u /* the pages of 256 MiB, the most RAM a board has */
#define STACK_SLOTS_BYTES 0x00200000u /* 64 data-stack slots, then 64 return-stack slots */
#define SLOT_SIZE 0x4000u /* 16 KiB per stack slot */
#define SLOT_COUNT 64u
#define RAM_END (*CONS32_RAM_SIZE) /* RAM ends at RAM_SIZE: the only memory a buffer may name */

extern char __kernel_start[]; /* the kernel's first byte, where the boot stage placed it */

/* The native v5 context keeps the pair tuple after the eight-word v2 context prefix. */
enum {
    CONTEXT_DSP,
    CONTEXT_RSP,
    CONTEXT_FP,
    CONTEXT_DS_LIMIT,
    CONTEXT_DS_BASE,
    CONTEXT_RS_LIMIT,
    CONTEXT_RS_BASE,
    CONTEXT_IE,
    CONTEXT_PAIR_BASE,
    CONTEXT_PAIR_CURSOR,
    CONTEXT_PAIR_LIMIT,
#if __CONS32_PROFILE__
    CONTEXT_FAULT_COUNT,
    CONTEXT_FAULT_FIRST,
    CONTEXT_FAULT_KIND,
    CONTEXT_FAULT_CONTROL,
    CONTEXT_CLOCK_HIGH_LATCH,
#endif
    CONTEXT_WORDS
};

#if __CONS32_PROFILE__
#define switch_task_context(save, load) __builtin_switch_context_v5_1(save, load)
#else
#define switch_task_context(save, load) __builtin_switch_context_v5(save, load)
#endif

/* The records MCP reads (spec/abi/kernel-v2.md#records). */
#define INFO_MAGIC_WORD 0x4B323343u /* "C32K" as little-endian bytes */
#define TASK_CAPACITY 64u
#define IDLE_ID 0   /* the idle task, which boot becomes */
#define KERNEL_ID 1 /* the task boot spawns to run KernelMain */
#define TASK_WAIT_NONE (-1)
#if __CONS32_PROFILE__
#define CRASH_RECORD_VERSION 2u
#define CRASH_REFUSAL_CAUSE 32u
#define CRASH_RECORD_WORDS 33u
#else
#define CRASH_RECORD_WORDS 32u
#endif
#define SYMBOL_CAPACITY 1024u
#define SYMBOL_NAME_SIZE 24u
#define SHIM_SIZE 8u

/* Tasks (spec/abi/kernel-v1.md#tasks-and-time). */
#define TASK_PRIORITIES 3u
#define DEFAULT_HEAP_PAGES 16u
#define TIMER_PERIOD_EDGES 160000u /* one tick, 10 ms at the nominal 16 MHz */
#define MS_PER_TICK 10u
#define SLICE_TICKS 1u
#define BACKTRACE_MAX 13u
#define DIR_PATH_MAX 256u /* a canonical current directory and its NUL */

/* Panic leaves this TOS ("PANC"). */
#define PANIC_TOS 0x50414E43u

/* Word indexes of the info block's fields. */
enum {
    INFO_MAGIC,
    INFO_VERSION,
    INFO_CRASH_RECORD,
    INFO_TASK_TABLE,
    INFO_TASK_CAPACITY,
    INFO_SYMBOL_TABLE,
    INFO_SYMBOL_COUNT,
    INFO_SYMBOL_CAPACITY,
    INFO_CURRENT_TASK,
    INFO_TICKS,
    INFO_POOL_START,
    INFO_POOL_END,
    INFO_RAM_SIZE,
    INFO_SHIM_BLOCK,
    INFO_CRASH_VERSION,
    INFO_WORKSPACE,
    INFO_FS_ACTIVE,
    INFO_WORKSPACE_VERSION,
    INFO_CON_RECORD /* the console record (spec/abi/kernel-v6.md#the-console-record) */
};

/* One export: a name and the function its shim jumps to. */
typedef struct KExport {
    const char *name;
    const void *target;
} KExport;

/* One symbol table entry, 32 bytes. A target of 0 means the symbol was withdrawn. */
typedef struct KSymbol {
    char name[SYMBOL_NAME_SIZE];
    uint32_t shim;
    uint32_t target;
} KSymbol;

/* One task table entry, 64 bytes (spec/abi/kernel-v1.md#task-table), as TaskInfo copies it. */
typedef KTaskInfo KTaskEntry;

#if __CONS32_PROFILE__
typedef struct KEdge {
    uint32_t lo;
    uint32_t hi;
} KEdge;
#endif

/* A task's control block. Task i runs on stack slot i and its table entry is entry i. */
typedef struct Task {
    uint32_t context[CONTEXT_WORDS]; /* saved while the task is switched out */
    KTaskEntry *entry;
    struct Task *next;  /* the next task in its ready queue or in the sleep list */
    uint32_t depth;     /* kernel_lock depth while the task is switched out */
    uint32_t program_depth; /* the ProgramLock levels it holds, at most 16, part of depth */
    uint32_t wake_tick; /* while sleeping */
    int32_t waiting_for; /* while blocked in TaskWait */
    int32_t wait_result;
    uint32_t heap_base;  /* the heap's first run, 0 when the task uses the system heap */
    uint32_t pair_base;  /* the base of this task's managed pair binding, or 0 */
    struct Task *owner;  /* whose run table holds its PagesTake runs: its program's, or its own */
    char cwd[DIR_PATH_MAX]; /* the current directory, a canonical absolute path */
    uint32_t code_block;    /* a loaded program's code block, a run of pool pages, 0 for none */
    uint32_t code_pages;
    uint32_t text_bytes;    /* .text starts at code_block, before .data and .bss */
    KTrapGuard trap_guard;   /* recovery_entry is zero when disarmed */
    KTrapResult trap_result; /* reason is zero when there is no unread record */
#if __CONS32_PROFILE__
    uint32_t trap_guard_address;
    uint32_t trap_guard_opcode;
    uint32_t trap_refusal_cause;
    KEdge alarm;
    uint32_t wake_value; /* while blocked in WaitFrame or SoundWait: what its wake returns */
#endif
    uint8_t *load_file;     /* while the task is in TaskRun: the object, read into a pool run */
    uint32_t load_file_pages;
    uint32_t load_block;    /* and the code block being linked, both freed if the task ends */
    uint32_t load_pages;
    char **argv;            /* a program's, in its own run, or NULL for a task that is no program */
    int32_t argc;
    char *no_args;          /* the one-NULL argv TaskArgv gives a task that is no program */
    struct VConsole *vcon;  /* the console it writes, its starter's (vcon.h), never NULL */
    int32_t children;       /* the console ConChildren picked for the tasks it starts, 0 for its own */
    struct TaskPipe *pipe_input, *pipe_output;
    bool pipe_suspended;
    struct GraphicsHold *hold; /* the screen-lending hold that holds it (task_hold.c), or NULL */
    uint32_t held_state;       /* while held: the state it resumes in, ready, sleeping or blocked */
    bool ending; /* set from the start of its end: a wake in a window of the end is dropped */
} Task;

/* What TaskRunWith gives a program task: its path, which becomes argv[0], and its arguments,
 * NULL for none, measured by args_measure before the lock is taken. */
typedef struct TaskArgs {
    const char *path;
    const char *args;
    uint32_t path_length; /* without the NUL */
    uint32_t args_length; /* without the NUL, 0 for none */
    uint32_t argc;
    bool packed;
} TaskArgs;

/* exports.c */
extern const KExport kernel_exports[];
extern const uint32_t kernel_export_count;

/* info.c: the info block. */
void info_invalidate(void);
void info_init(void);
void info_set(uint32_t field, uint32_t value);
bool workspace_init(void);
bool workspace_pending(void);
void workspace_service(void);
void task_wait_session(int32_t id);
void task_serve_workspace(void);
void task_wake_session(void);
bool workspace_run_worker(int32_t id);
int32_t task_wait_timed(int32_t id, uint32_t timeout_ms, bool *timed_out);
int32_t task_run_packed(const char *path, const char *args, uint32_t length);
int32_t args_measure_packed(TaskArgs *out, const char *path, const char *args, uint32_t length);

/* con_record.c: the console record's address, and its part in the timer tick. */
uint32_t con_record_address(void);
void con_record_tick(void);

/* console.c: the console exports, which write the caller's console (vcon.h). */
void console_palette_init(void);
int console_print(const char *fmt, ...);
int console_vprint(const char *fmt, va_list ap);

/* task.c: control blocks, spawn and exit. */
extern KTaskEntry kernel_task_table[TASK_CAPACITY];
extern uint32_t task_made; /* the count of tasks task_prepare has made, read under the lock */
void task_init(void);
int32_t task_prepare(void (*start)(void), uint32_t entry, const char *name, int32_t priority,
                     uint32_t heap_pages, const TaskArgs *args, Task **out);
void task_start(Task *task);
int32_t task_create(void (*start)(void), uint32_t entry, const char *name, int32_t priority,
                    uint32_t heap_pages);
int32_t task_spawn(void (*fn)(void), const char *name, int32_t priority, uint32_t heap_pages);
Task *task_get(uint32_t id);
void task_release(Task *task, int32_t code);
void task_prepare_trapped(void);
void task_prepare_reap(void);
void task_end(Task *task, int32_t code);

/* owner.c: the program that owns a task's page runs and ends it. */
Task *task_owner_of(uint32_t entry, Task *task);
/* backtrace.c: the return addresses on slot's return stack from rsp, innermost first. */
uint32_t trap_backtrace(uint32_t slot, uint32_t rsp, uint32_t fp, uint32_t *out);
Task *calling_program(uint32_t frame);
void task_disown(Task *task);
uint32_t task_entry_of(uint32_t address);

/* The interrupt sources the kernel enables. */
#define IRQ_DISK_READY (1u << 3)
#define IRQ_INPUT 4u /* input FIFO not empty, a level source */

/* sched.c: the lock, task switches, the interrupt handler, yield and sleep. */
void kernel_lock(void);
uint32_t kernel_lock_depth(void);
void kernel_unlock(void);
void sched_init(Task *idle);
void sched_start(void);
void sched_set_period(uint32_t edges);
Task *sched_current(void);
extern Task *__shared sched_running; /* sched_current without the call, set from boot on */
void sched_preempt(void);
void kernel_window(void);
void sched_restart(Task *task, void (*entry)(void));
extern void (*kernel_window_hook)(void);
extern void (*trap_line_hook)(void); /* trap.c: a test kernel's fault in the TRAP line */
void Schedule(void);
void sched_leave(void);
bool sched_trap_recoverable(void);
bool sched_can_block_locked(void);
void disk_interrupt(void);
void disk_waiter_end(Task *task);
void sched_trap_reset(void);

/* queue.c: the ready queues and the sleep list. A held task (task_hold.c) is on neither, and
 * sched_ready only records that it would be ready. */
void sched_ready(Task *task);
void sched_remove(Task *task);
Task *queue_first(void);
Task *queue_take(void);
void queue_sleep(Task *task, uint32_t wake_tick);
void queue_wake(uint32_t ticks);

/* task_hold.c: the held state of a lent screen's borrower (spec/abi/kernel-v6.md#the-held-state). */
void task_hold(Task *task, struct GraphicsHold *hold);
void task_unhold(Task *task);
bool task_blocked(const Task *task);

/* input.c and input_queue.c: console input, a queue per console for its foreground task
 * (input.h). */
void input_init(void);
void input_interrupt(void);
void input_interrupt_end(bool ticked);
bool input_resume_open(void);
extern __shared bool input_paused;

void input_set_home(int32_t id);
void input_queue_put(uint32_t event);
void sound_task_end(Task *task);
bool sound_hold(Task *task);
void sound_resume(Task *task);
void graphics_task_end(Task *task);
bool graphics_hold_worker(int32_t id); /* graphics_worker.c: the save task, which no kill ends */
void input_task_end(Task *task);

/* fs.c: the file system lock. An ending task gives it up, and a kill of its owner waits. It also
 * has the check, which every call that writes to a caller's buffer makes, that the buffer lies in
 * RAM: 0, or -4. */
void fs_task_end(Task *task);
bool fs_defer_kill(Task *task);
bool fs_call_active(const Task *task);
Task *fs_call_task(void);
int32_t fs_check_buffer(const void *buf, uint32_t size);

/* args.c: a program task's arguments, in a run of their own. */
int32_t args_measure(TaskArgs *out, const char *path, const char *args);
uint32_t args_bytes(const TaskArgs *args);
void args_place(Task *task, const TaskArgs *args, void *at);

/* unload.c: an ending task's program is unloaded (spec/abi/elf-v1.md), and the pages that code
 * blocks hold. */
void load_task_end(Task *task);
uint32_t load_code_pages(void);

/* trap.c: the trap handler and the crash record. */
extern uint32_t kernel_crash_record[CRASH_RECORD_WORDS];
void trap_init(void);
void KernelTrap(void);
void trap_task_release(Task *task);
void trap_line_release(const Task *task);
#if __CONS32_PROFILE__
bool trap_guard_device_matches(const Task *task, uint32_t address, uint32_t kind);
#endif

/* heap.c: the runs of pages each task holds, at most TASK_RUNS: its heap's first run, a program's
 * arguments and its PagesTake and PagesTakeCode runs. */
#define TASK_RUNS 64u
int32_t heap_task_create(Task *task, uint32_t pages, const TaskArgs *args);
void heap_task_destroy(Task *task);
void heap_task_hand_over(Task *ending, Task *holder);
uint32_t heap_task_pages(const Task *task);
uint32_t heap_pair_pages(const Task *program, uint32_t base);
#if __CONS32_PROFILE__
uint32_t heap_file_run(const Task *program, uint32_t address, uint32_t bytes);
bool disk_file_run_pinned(uint32_t base);
void disk_file_task_end(const Task *task);
#endif
uint32_t heap_code_pages(void);

/* pairs.c: task-local pair bindings (spec/abi/kernel-v3.md#page-and-pair-services). */
bool pair_run_pinned(uint32_t base);
void pair_task_release(Task *task);
void pair_reset_context(uint32_t *context);

/* memory.c: the system heap and the page pool. Code blocks and file buffers take the lowest run
 * that fits, heaps the highest (PagesAlloc). Each returns a run's base, or 0 when none fits. */
void memory_heap_init(void);
void memory_pool_init(void);
uint32_t pool_take_low(uint32_t pages);
uint32_t pool_take_high(uint32_t pages);
uint32_t PagesAlloc(uint32_t n);
void PagesFree(uint32_t base, uint32_t n);
uint32_t pool_pages(void);
uint32_t pool_largest_run(void);
uint32_t memory_pages_used(void);

/* slots.c: the stack slots at the top of RAM, placed by slots_init from RAM_SIZE. */
void slots_init(void);
uint32_t slot_data_limit(uint32_t slot);
uint32_t slot_return_limit(uint32_t slot);
void slots_fresh_context(uint32_t slot, void (*entry)(void), uint32_t ie, uint32_t *context);

/* symbols.c: the symbol table and its shims. */
void symbols_init(void);
uint32_t symbols_count(void);
const KSymbol *symbols_table(void);
int32_t SymExport(const char *name, uint32_t target);
void SymWithdraw(const char *name);
void WithdrawnSymbol(void);
int32_t symbols_exportable(const char *name, uint32_t *new_entries);
void symbols_withdraw_range(uint32_t base, uint32_t end);

/* panic.c */
void Panic(const char *message);
void kernel_halt(uint32_t tos);

/* shell.c: run a session program and supervise it, and session.c: choose it from
 * /SYS/BOOT.CFG and fall back to the shell. */
#define SHELL_PATH "/BIN/SHELL"
#define SUPERVISE_QUICK_ENDS 5u /* quick ends in a row after which supervision gives up */
#define SUPERVISE_GAVE_UP 1     /* kernel_supervise's result then */
int32_t kernel_supervise(const char *path, uint32_t full_tries);
void kernel_run_session(void);

/* main.c in the real kernel, replaced by demos or the test kernel. */
void KernelMain(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
