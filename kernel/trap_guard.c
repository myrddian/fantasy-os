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
#if __CONS32_PROFILE__
        task->trap_guard_address = 0;
        task->trap_guard_opcode = 0;
#endif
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
#if __CONS32_PROFILE__
    task->trap_refusal_cause = 0;
#endif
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
#if __CONS32_PROFILE__
    task->trap_guard_address = 0;
    task->trap_guard_opcode = 0;
    task->trap_refusal_cause = 0;
#endif
}

#if __CONS32_PROFILE__
#define NATIVE_LIT 0x01u
#define NATIVE_LOAD 0x0Cu
#define NATIVE_STORE 0x0Du
#define NATIVE_RET 0x11u
#define NATIVE_LEAVE 0x31u

static bool device_address(uint32_t address)
{
    return address % 4u == 0 &&
           ((address >= 0xF0000000u && address <= 0xF005FFFFu) ||
            (address >= 0xF0100000u && address <= 0xF02FFFFFu));
}

/* Only a single full-word device access, with a literal address and a return, can be guarded.
 * Check before reading instruction words, and repeat at delivery in case text changed. */
static bool device_leaf(const Task *owner, uint32_t pc, uint32_t address)
{
    const uint32_t *code = (const uint32_t *)(pc - 8u);

    if (!device_address(address) || pc < 8u || !text_pc(owner, pc - 8u) ||
        !text_pc(owner, pc + 4u)) {
        return false;
    }
    return code[0] == NATIVE_LIT && code[1] == address &&
           (code[2] == NATIVE_LOAD || code[2] == NATIVE_STORE) &&
           (code[3] == NATIVE_RET ||
            (code[3] == NATIVE_LEAVE && text_pc(owner, pc + 8u) && code[4] == NATIVE_RET));
}

bool trap_guard_device_matches(const Task *task, uint32_t address, uint32_t kind)
{
    uint32_t pc = task->trap_guard.pc;
    uint32_t opcode = (kind & KTRAP_REFUSAL_WRITE) != 0 ? NATIVE_STORE : NATIVE_LOAD;

    return address == task->trap_guard_address && opcode == task->trap_guard_opcode &&
           device_leaf(task->owner, pc, address) && *(const uint32_t *)pc == opcode;
}

static int32_t arm_device(Task *task, uint32_t frame, const KDeviceTrapGuard *guard)
{
    KDeviceTrapGuard copy;

    if (!valid_caller(task, frame) || !valid_buffer(guard, sizeof copy)) {
        return KERR_INVALID;
    }
    memcpy(&copy, guard, sizeof copy);
    if (!text_pc(task->owner, copy.recovery_entry) ||
        !device_leaf(task->owner, copy.pc, copy.fault_address)) {
        return KERR_INVALID;
    }
    if (task->trap_guard.recovery_entry != 0 || task->trap_result.reason != 0) {
        return KERR_BUSY;
    }
    task->trap_guard.pc = copy.pc;
    task->trap_guard.recovery_entry = copy.recovery_entry;
    task->trap_guard.reason_mask = 1u << KTRAP_DEVICE_REFUSAL;
    task->trap_guard_address = copy.fault_address;
    task->trap_guard_opcode = *(const uint32_t *)copy.pc;
    return 0;
}

int32_t TrapGuardDevice(const KDeviceTrapGuard *guard)
{
    uint32_t frame = __builtin_rdctx(6);
    int32_t result;

    kernel_lock();
    result = arm_device(sched_current(), frame, guard);
    kernel_unlock();
    return result;
}

int32_t TrapTakeV2(KTrapResultV2 *out)
{
    uint32_t frame = __builtin_rdctx(6);
    int32_t result = KERR_INVALID;
    Task *task;
    uint32_t cause;

    kernel_lock();
    task = sched_current();
    cause = task->trap_refusal_cause;
    if (valid_buffer(out, sizeof *out)) {
        result = take(task, frame, &out->trap);
        if (result == 0) {
            out->refusal_cause = cause;
        }
    }
    kernel_unlock();
    return result;
}

int32_t DeviceFaultStrict(uint32_t strict)
{
    uint32_t previous;

    if (strict > 1u) {
        return KERR_INVALID;
    }
    kernel_lock();
    previous = __builtin_rdctx(14);
    __builtin_wrctx(14, strict);
    kernel_unlock();
    return (int32_t)previous;
}
#endif
