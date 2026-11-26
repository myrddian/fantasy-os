#include "kernel.h"

/* The trap handler and the crash record (spec/abi/kernel-v1.md#traps). A trap is delivered to
 * KernelTrap on a trap stack of its own in kernel BSS (spec/isa/native-v3.md#trap-delivery). The
 * handler records the trap, kills the task and runs the next one. A trap in the idle task is a
 * panic. */

/* Word indexes of the 76-byte trap frame (spec/isa/native-v3.md#trap-frame). */
enum {
    FRAME_STATUS,
    FRAME_REASON,
    FRAME_PC,
    FRAME_NPC,
    FRAME_DSP,
    FRAME_RSP,
    FRAME_FP,
    FRAME_DS_LIMIT,
    FRAME_DS_BASE,
    FRAME_RS_LIMIT,
    FRAME_RS_BASE,
    FRAME_IE,
    FRAME_FAULT_ADDRESS,
    FRAME_TRAP_DS_LIMIT,
    FRAME_TRAP_DS_BASE,
    FRAME_TRAP_DSP,
    FRAME_TRAP_RS_LIMIT,
    FRAME_TRAP_RS_BASE,
    FRAME_TRAP_RSP,
    FRAME_WORDS
};

/* Word indexes of the crash record. */
enum {
    CRASH_SEQUENCE,
    CRASH_TASK,
    CRASH_NAME,
    CRASH_FRAME = CRASH_NAME + TASK_NAME_SIZE / 4,
    CRASH_BACKTRACE_COUNT = CRASH_FRAME + FRAME_FAULT_ADDRESS,
    CRASH_BACKTRACE
};

#define TRAP_DATA_WORDS 256u    /* 1 KiB */
#define TRAP_RETURN_WORDS 1024u /* 4 KiB */

uint32_t kernel_crash_record[CRASH_RECORD_WORDS];

static uint32_t trap_frame[FRAME_WORDS];
static uint32_t trap_data_stack[TRAP_DATA_WORDS];
static uint32_t trap_return_stack[TRAP_RETURN_WORDS];

/* Fills the frame's trap stack and installs KernelTrap. */
void trap_init(void)
{
    uint32_t ds_base = (uint32_t)&trap_data_stack[TRAP_DATA_WORDS];
    uint32_t rs_base = (uint32_t)&trap_return_stack[TRAP_RETURN_WORDS];

    trap_frame[FRAME_STATUS] = 0;
    trap_frame[FRAME_TRAP_DS_LIMIT] = (uint32_t)trap_data_stack;
    trap_frame[FRAME_TRAP_DS_BASE] = ds_base;
    trap_frame[FRAME_TRAP_DSP] = ds_base;
    trap_frame[FRAME_TRAP_RS_LIMIT] = (uint32_t)trap_return_stack;
    trap_frame[FRAME_TRAP_RS_BASE] = rs_base;
    trap_frame[FRAME_TRAP_RSP] = rs_base;
    __builtin_settvec(trap_frame, &KernelTrap);
}

/* Follows the frame chain from fp through the return stack of slot, innermost frame first. Each
 * frame holds the caller's FP at fp and the return address at fp + 4. The walk stops at a frame
 * outside the slot or one that does not lead outward. Returns the number of addresses stored. */
static uint32_t backtrace(uint32_t slot, uint32_t fp, uint32_t *out)
{
    uint32_t limit = RETURN_SLOTS_START + slot * SLOT_SIZE;
    uint32_t base = limit + SLOT_SIZE;
    uint32_t count = 0;

    while (count < BACKTRACE_MAX && fp >= limit && fp <= base - 8u && fp % 4u == 0) {
        const uint32_t *frame = (const uint32_t *)fp;

        out[count] = frame[1];
        count++;
        if (frame[0] <= fp) {
            break;
        }
        fp = frame[0];
    }
    return count;
}

/* Writes the record for a trap in task, the sequence last. */
static void record_crash(const Task *task)
{
    uint32_t *record = kernel_crash_record;
    const uint32_t *name = (const uint32_t *)task->entry->name;
    uint32_t i;

    record[CRASH_TASK] = task->entry->id;
    for (i = 0; i < TASK_NAME_SIZE / 4; i++) {
        record[CRASH_NAME + i] = name[i];
    }
    for (i = FRAME_REASON; i <= FRAME_FAULT_ADDRESS; i++) {
        record[CRASH_FRAME + i - FRAME_REASON] = trap_frame[i];
    }
    for (i = 0; i < BACKTRACE_MAX; i++) {
        record[CRASH_BACKTRACE + i] = 0;
    }
    record[CRASH_BACKTRACE_COUNT] =
        backtrace(task->entry->id, trap_frame[FRAME_FP], &record[CRASH_BACKTRACE]);
    record[CRASH_SEQUENCE]++;
}

/* Entered by trap delivery on the trap stack with interrupts off. It never returns. */
void KernelTrap(void)
{
    Task *task = sched_current();

    kernel_lock();
    record_crash(task);
    if (task->entry->id == 0) {
        Panic("trap in the idle task");
    }
    sched_trap_reset();
    Print("TRAP task %u %s: reason %u at %08x\n", task->entry->id, task->entry->name,
          trap_frame[FRAME_REASON], trap_frame[FRAME_PC]);
    trap_frame[FRAME_STATUS] = 0;
    task_end(task, -1);
    Panic("KernelTrap: the trapped task did not end");
}
