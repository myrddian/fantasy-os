/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>
#include <string.h>

#define REASON_DIVIDE 9u
#define DIVIDE_MASK (1u << REASON_DIVIDE)
#define DIVIDEND 0x6543210u
#define NATIVE_LONG 0xfeu
#define NATIVE_LIT 0x01u
#define NATIVE_DIV 0x22u
#define NATIVE_LEAVE 0x31u
#define NATIVE_RET 0x11u
#define PAGE_SIZE 4096u

static KTrapGuard guard;
static uint32_t fault_pc;
static int32_t task_id;
static uint32_t pair_run;
static bool leave_record;
static bool repeat_unarmed;
static uint32_t data_object = 1;
static KTrapResult empty_record;
static uint32_t fault_dsp; /* DSP at main's call of fault: its locals may be on the stack */

static void fault(void)
{
    asm { LIT DIVIDEND; LIT 0; DIV; DROP }
}

/* Find the precise opcode in the literal instruction sequence, independent of the compiler's
 * function prologue and the address the loader chose. */
static uint32_t divide_pc(void)
{
    const uint8_t *code = (const uint8_t *)&fault;
    const uint8_t sequence[] = {
        NATIVE_LONG, NATIVE_LIT, (uint8_t)DIVIDEND, (uint8_t)(DIVIDEND >> 8),
        (uint8_t)(DIVIDEND >> 16), (uint8_t)(DIVIDEND >> 24), NATIVE_LIT, 0, NATIVE_DIV, 0,
    };

    for (uint32_t i = 0; i < 16u; i += code[i] == NATIVE_LONG ? 6u : 2u) {
        if (code[i] == NATIVE_LEAVE || code[i] == NATIVE_RET) {
            break;
        }
        if (code[i] == NATIVE_LONG && memcmp(code + i, sequence, sizeof sequence) == 0) {
            return (uint32_t)(code + i + 8u);
        }
    }
    return 0;
}

static void fail(int code)
{
    TaskExit(code);
}

static void recovered(void)
{
    uint32_t dsp = __builtin_rdctx(0);
    uint32_t fp = __builtin_rdctx(6);
    KTaskMem memory;
    KTrapResult result;
    uint32_t end = pair_run + PAGE_SIZE;

    if (TaskId() != task_id || __builtin_rdctx(7) != 1 || TaskMem(task_id, &memory) != 0 ||
        dsp != memory.data_base || fp != memory.return_base - 4u ||
        __builtin_rdctx(8) != pair_run || __builtin_rdctx(9) != end || __builtin_rdctx(10) != end) {
        fail(11);
    }
    if (leave_record) {
        TaskExit(0);
    }
    if (repeat_unarmed) {
        fault();
        fail(16);
    }

    result.reason = 0x12345678u;
    guard.pc = fault_pc;
    if (TrapGuard(NULL) != 0 || TrapGuard(&guard) != KERR_BUSY ||
        TrapTake((KTrapResult *)((uint8_t *)&result + 1)) != KERR_INVALID ||
        TrapTake((KTrapResult *)(*CONS32_RAM_SIZE - 4u)) != KERR_INVALID ||
        result.reason != 0x12345678u || TrapTake(&result) != 0) {
        fail(12);
    }
    if (result.reason != REASON_DIVIDE || result.pc != fault_pc || result.npc != fault_pc + 2u ||
        result.fault_address != 0 || result.dsp != fault_dsp - 8u ||
        result.rsp < memory.return_limit || result.rsp >= memory.return_base ||
        result.fp != result.rsp) {
        fail(13);
    }
    if (TrapTake(&result) != KERR_NOT_FOUND || result.reason != REASON_DIVIDE ||
        TrapGuard(&guard) != 0 || TrapGuard(NULL) != 0 || PairArenaConfigure(0) != 0) {
        fail(14);
    }
    PagesGive(pair_run);
    TaskExit(0);
}

static bool registration_checks(void)
{
    uint32_t arm_pc = guard.pc;
    uint32_t recovery = guard.recovery_entry;
    uint32_t ram = *CONS32_RAM_SIZE;
    uint32_t code_run = PagesTakeCode(1);

    if (code_run == 0 || TrapTake(&empty_record) != KERR_NOT_FOUND ||
        TrapTake(NULL) != KERR_INVALID ||
        TrapGuard((const KTrapGuard *)((const uint8_t *)&guard + 1)) != KERR_INVALID ||
        TrapGuard((const KTrapGuard *)(ram - 4u)) != KERR_INVALID) {
        return false;
    }
    guard.pc += 1u;
    if (TrapGuard(&guard) != KERR_INVALID) {
        return false;
    }
    guard.pc = arm_pc;
    guard.recovery_entry = (uint32_t)&data_object;
    if (TrapGuard(&guard) != KERR_INVALID) {
        return false;
    }
    guard.recovery_entry = code_run;
    if (TrapGuard(&guard) != KERR_INVALID) {
        return false;
    }
    PagesGive(code_run);
    guard.recovery_entry = recovery;
    guard.reason_mask = 0;
    if (TrapGuard(&guard) != KERR_INVALID) {
        return false;
    }
    guard.reason_mask = DIVIDE_MASK | (1u << 12);
    if (TrapGuard(&guard) != KERR_INVALID) {
        return false;
    }
    guard.reason_mask = DIVIDE_MASK;
    return true;
}

int GuardForeign(void)
{
    return TrapGuard(NULL) == KERR_INVALID && TrapTake(&empty_record) == KERR_INVALID ? 0 : 1;
}

void GuardFault(void)
{
    KTrapGuard local;

    local.pc = divide_pc();
    local.recovery_entry = (uint32_t)&recovered;
    local.reason_mask = DIVIDE_MASK;
    if (local.pc == 0 || TrapGuard(&local) != 0) {
        fail(15);
    }
    __builtin_ei();
    fault();
}

int main(void)
{
    int32_t argc;
    char **argv = TaskArgv(&argc);
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "wait") == 0) {
        for (;;) {
            TaskSleep(10);
        }
    }

    fault_pc = divide_pc();
    guard.pc = fault_pc;
    guard.recovery_entry = (uint32_t)&recovered;
    guard.reason_mask = DIVIDE_MASK;
    pair_run = PagesTake(1);
    task_id = TaskId();
    leave_record = strcmp(mode, "pending") == 0;
    repeat_unarmed = strcmp(mode, "unarmed") == 0;

    if (fault_pc == 0 || pair_run == 0 || PairArenaConfigure(pair_run) != 0 ||
        !registration_checks()) {
        return 1;
    }
    if (strcmp(mode, "pc") == 0) {
        guard.pc -= 2u;
    }
    if (strcmp(mode, "reason") == 0) {
        guard.reason_mask = 1u << 7;
    }
    if (TrapGuard(&guard) != 0 || TrapGuard(&guard) != KERR_BUSY) {
        return 2;
    }
    if (strcmp(mode, "armed") == 0) {
        return 0;
    }
    if (strcmp(mode, "other") == 0) {
        int32_t child = TaskSpawnFn(&fault, "other guard", TASK_BACKGROUND, 1);
        return child > 0 && TaskWait(child) == -1 && TrapGuard(NULL) == 0 ? 0 : 5;
    }
    if (strcmp(mode, "disarm") == 0 && TrapGuard(NULL) != 0) {
        return 3;
    }

    /* The active record is independent of the descriptor after the call. */
    guard.pc = 0;
    TaskYield();
    if (strcmp(mode, "ie") == 0) {
        __builtin_di();
    }
    fault_dsp = __builtin_rdctx(0);
    fault();
    return 4;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
