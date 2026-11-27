#include "kernel.h"

#include <string.h>

#define TRAP_GUARD_REASONS ((1u << 5) | (1u << 6) | (1u << 7) | (1u << 9))

/* Only complete aligned words inside the owner's .text qualify. The loaded block also contains
 * other ELF sections and padding, so its page count is insufficient for this check. */
static bool text_pc(const Task *owner, uint32_t pc)
{
    return owner->code_block != 0 && owner->text_bytes >= 4u && pc != 0 && pc % 4u == 0 &&
           pc >= owner->code_block && pc - owner->code_block <= owner->text_bytes - 4u;
}

static bool valid_buffer(const void *ptr, uint32_t bytes)
{
    return (uint32_t)ptr % 4u == 0 && fs_check_buffer(ptr, bytes) == 0;
}

static bool valid_caller(const Task *task, uint32_t frame)
{
    return task->owner->code_block != 0 && calling_program(frame) == task->owner;
}

/* Public calls capture their own FP before calling a helper, so FP+4 resolves the caller. */
static int32_t arm(Task *task, uint32_t frame, const KTrapGuard *guard)
{
    KTrapGuard copy;

    if (!valid_caller(task, frame)) {
        return KERR_INVALID;
    }
    if (guard == NULL) {
        memset(&task->trap_guard, 0, sizeof task->trap_guard);
        return 0;
    }
    if (!valid_buffer(guard, sizeof copy)) {
        return KERR_INVALID;
    }
    memcpy(&copy, guard, sizeof copy);
    if (!text_pc(task->owner, copy.pc) || !text_pc(task->owner, copy.recovery_entry) ||
        copy.reason_mask == 0 || (copy.reason_mask & ~TRAP_GUARD_REASONS) != 0) {
        return KERR_INVALID;
    }
    if (task->trap_guard.recovery_entry != 0 || task->trap_result.reason != 0) {
        return KERR_BUSY;
    }
    memcpy(&task->trap_guard, &copy, sizeof copy);
    return 0;
}

int32_t TrapGuard(const KTrapGuard *guard)
{
    uint32_t frame = __builtin_rdctx(6);
    int32_t result;

    kernel_lock();
    result = arm(sched_current(), frame, guard);
    kernel_unlock();
    return result;
}

static int32_t take(Task *task, uint32_t frame, KTrapResult *out)
{
    if (!valid_caller(task, frame) || !valid_buffer(out, sizeof *out)) {
        return KERR_INVALID;
    }
    if (task->trap_result.reason == 0) {
        return KERR_NOT_FOUND;
    }
    memcpy(out, &task->trap_result, sizeof *out);
    memset(&task->trap_result, 0, sizeof task->trap_result);
    return 0;
}

int32_t TrapTake(KTrapResult *out)
{
    uint32_t frame = __builtin_rdctx(6);
    int32_t result;

    kernel_lock();
    result = take(sched_current(), frame, out);
    kernel_unlock();
    return result;
}

void trap_task_release(Task *task)
{
    memset(&task->trap_guard, 0, sizeof task->trap_guard);
    memset(&task->trap_result, 0, sizeof task->trap_result);
}
