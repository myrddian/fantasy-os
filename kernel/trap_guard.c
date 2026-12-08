/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include "../compiler/elf_text.h"

#include <string.h>

#define TRAP_GUARD_REASONS ((1u << 5) | (1u << 6) | (1u << 7) | (1u << 9))

static ElfText owner_text(const Task *owner)
{
    return (ElfText){(const uint8_t *)owner->code_block, owner->text_bytes, NULL};
}

/* Decode from the owner's text start to find both current boundaries. This also
 * rules out even addresses inside preceding long operands. */
static bool text_starts(const Task *owner, uint32_t first, uint32_t second)
{
    ElfText text = owner_text(owner);
    uint32_t offset = 0;
    ElfInstruction ins;
    bool found_first = false;

    if (owner->code_block == 0 || first < owner->code_block || second < owner->code_block) {
        return false;
    }
    first -= owner->code_block;
    second -= owner->code_block;
    if (first > second) {
        uint32_t swap = first;

        first = second;
        second = swap;
    }
    if (((first | second) & 1u) != 0 || second >= text.size) {
        return false;
    }
    while (offset <= second && elf_text_decode(&text, offset, &ins)) {
        found_first = found_first || offset == first;
        if (offset == second) {
            return found_first;
        }
        offset += ins.size;
    }
    return false;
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
    if (!text_starts(task->owner, copy.pc, copy.recovery_entry) ||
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
    trap_line_release(task);
    memset(&task->trap_guard, 0, sizeof task->trap_guard);
    memset(&task->trap_result, 0, sizeof task->trap_result);
#if __CONS32_PROFILE__
    task->trap_guard_address = 0;
    task->trap_guard_opcode = 0;
    task->trap_refusal_cause = 0;
#endif
}

#if __CONS32_PROFILE__
static bool device_address(uint32_t address)
{
    return address % 4u == 0 &&
           ((address >= 0xF0000000u && address <= 0xF005FFFFu) ||
            (address >= 0xF0100000u && address <= 0xF02FFFFFu));
}

/* A device guard covers a long literal, one word access and its epilogue. */
static uint32_t device_leaf(const Task *owner, uint32_t pc, uint32_t recovery, uint32_t address)
{
    ElfText text = owner_text(owner);
    ElfInstruction ins;
    uint32_t offset;
    uint32_t opcode;

    if (!device_address(address) || pc < 6u || !text_starts(owner, pc - 6u, recovery)) {
        return 0;
    }
    offset = pc - owner->code_block;
    if (!elf_text_decode(&text, offset - 6u, &ins) || ins.op != OP_LIT ||
        ins.size != 6u || ins.operand != address ||
        !elf_text_decode(&text, offset, &ins) || (ins.op != OP_LOAD && ins.op != OP_STORE)) {
        return 0;
    }
    opcode = (uint32_t)ins.op;
    if (!elf_text_decode(&text, offset + 2u, &ins)) {
        return 0;
    }
    if (ins.op == OP_LEAVE && !elf_text_decode(&text, offset + 4u, &ins)) {
        return 0;
    }
    return ins.op == OP_RET ? opcode : 0;
}

bool trap_guard_device_matches(const Task *task, uint32_t address, uint32_t kind)
{
    uint32_t opcode = (kind & KTRAP_REFUSAL_WRITE) != 0 ? OP_STORE : OP_LOAD;

    return kind != 0 && address == task->trap_guard_address && opcode == task->trap_guard_opcode &&
           device_leaf(task->owner, task->trap_guard.pc, task->trap_guard.recovery_entry,
                       address) == opcode;
}

static int32_t arm_device(Task *task, uint32_t frame, const KDeviceTrapGuard *guard)
{
    KDeviceTrapGuard copy;
    uint32_t opcode;

    if (!valid_caller(task, frame) || !valid_buffer(guard, sizeof copy)) {
        return KERR_INVALID;
    }
    memcpy(&copy, guard, sizeof copy);
    opcode = device_leaf(task->owner, copy.pc, copy.recovery_entry, copy.fault_address);
    if (opcode == 0) {
        return KERR_INVALID;
    }
    if (task->trap_guard.recovery_entry != 0 || task->trap_result.reason != 0) {
        return KERR_BUSY;
    }
    task->trap_guard.pc = copy.pc;
    task->trap_guard.recovery_entry = copy.recovery_entry;
    task->trap_guard.reason_mask = 1u << KTRAP_DEVICE_REFUSAL;
    task->trap_guard_address = copy.fault_address;
    task->trap_guard_opcode = opcode;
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
