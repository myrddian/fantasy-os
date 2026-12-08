/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>
#include <string.h>

#define RAM_SIZE_REG 0xF005D000u
#define IRQ_ACK_REG 0xF005A008u
#define TIMER_VALUE_REG 0xF0052004u
#define VIDEO_SUBMIT_REG 0xF005C004u
#define HOLE_REG 0xF0060000u

#define COUNT 11
#define FIRST 12
#define KIND 13
#define STRICT 14
#define LATCH 17

static volatile uint32_t stage;
static uint32_t guarded_pc;
static bool legacy_copy;

static void check(bool ok, int32_t code)
{
    if (!ok) {
        TaskExit(code);
    }
}

static bool fault_state(uint32_t count, uint32_t first, uint32_t kind, uint32_t strict,
                        uint32_t high)
{
    return __builtin_rdctx(COUNT) == count && __builtin_rdctx(FIRST) == first &&
           __builtin_rdctx(KIND) == kind && __builtin_rdctx(STRICT) == strict &&
           __builtin_rdctx(LATCH) == high;
}

static void flagged_read(void)
{
    uint32_t value = *(volatile uint32_t *)IRQ_ACK_REG;

    check(value == 0xFFFFFFFFu, 31);
}

static void peer(void)
{
    check(fault_state(0, 0, 0, 0, 0), 32);
    flagged_read();
    __builtin_wrctx(COUNT, 0xFFFFFFFFu);
    __builtin_wrctx(LATCH, 0x11223344u);
    check(DeviceFaultStrict(1) == 0, 33);
    stage = 1;
    while (stage == 1) {
        TaskYield();
    }
    check(fault_state(0xFFFFFFFFu, IRQ_ACK_REG, 1, 1, 0x11223344u), 34);
    check(DeviceFaultStrict(0) == 1, 35);
    *(volatile uint32_t *)RAM_SIZE_REG = 1u;
    check(fault_state(0xFFFFFFFFu, IRQ_ACK_REG, 1, 0, 0x11223344u), 36);
}

static void clean_peer(void)
{
    check(fault_state(0, 0, 0, 0, 0), 37);
}

static int32_t interleave(void)
{
    bool reused = false;
    int32_t id;

    check(fault_state(0, 0, 0, 0, 0), 38);
    check(DeviceFaultStrict(2) == KERR_INVALID, 39);
    __builtin_wrctx(FIRST, 0x44556677u);
    __builtin_wrctx(KIND, 0x107u);
    __builtin_wrctx(LATCH, 0xAABBCCDDu);
    id = TaskSpawnFn(&peer, "profile-peer", TASK_INTERACTIVE, 1);
    check(id > 0, 40);
    while (stage == 0) {
        TaskYield();
    }
    check(fault_state(0, 0x44556677u, 0x107u, 0, 0xAABBCCDDu), 41);
    *(volatile uint32_t *)RAM_SIZE_REG = 1u;
    check(fault_state(1, RAM_SIZE_REG, 0x101u, 0, 0xAABBCCDDu), 42);
    stage = 2;
    check(TaskWait(id) == 0, 43);
    for (uint32_t i = 0; i < 64 && !reused; i++) {
        int32_t clean = TaskSpawnFn(&clean_peer, "profile-clean", TASK_INTERACTIVE, 0);

        check(clean > 0 && TaskWait(clean) == 0, 44);
        reused = clean == id;
    }
    check(reused && fault_state(1, RAM_SIZE_REG, 0x101u, 0, 0xAABBCCDDu), 45);
    return 71;
}

static void fault_leaf(void)
{
    asm { LIT 1; LIT RAM_SIZE_REG; STORE; LEAVE; RET }
}

static void opcode_leaf(void)
{
    asm { LIT 0; LIT VIDEO_SUBMIT_REG; STORE; LEAVE; RET }
}

/* The audited function starts with ENTER and a short value, then a long MMIO literal. */
static uint32_t leaf_pc(void (*leaf)(void), uint32_t address)
{
    const uint8_t *code = (const uint8_t *)leaf;
    uint32_t literal = 0;

    memcpy(&literal, code + 6, sizeof literal);
    if (code[0] != 0x30u || code[2] != 0x01u || code[4] != 0xfeu || code[5] != 0x01u ||
        literal != address || code[10] != 0x0du || code[11] != 0) {
        return 0;
    }
    return (uint32_t)(code + 10);
}

static bool exact_copy(const KTrapResult *result)
{
    return result->reason == KTRAP_DEVICE_REFUSAL && result->pc == guarded_pc &&
           result->npc == guarded_pc + 2u && result->fault_address == RAM_SIZE_REG &&
           result->dsp != 0 && result->rsp != 0 && result->fp != 0;
}

static void recovered(void)
{
    KTrapResultV2 result;

    check(fault_state(2, IRQ_ACK_REG, 1, 1, 0x76543210u) && __builtin_rdctx(7) == 1, 50);
    result.refusal_cause = 0x1234u;
    check(TrapTakeV2((KTrapResultV2 *)(*CONS32_RAM_SIZE - sizeof(KTrapResult))) == KERR_INVALID &&
          TrapTakeV2(NULL) == KERR_INVALID, 51);
    if (legacy_copy) {
        check(TrapTake(&result.trap) == 0 && exact_copy(&result.trap), 52);
        check(TrapTakeV2(&result) == KERR_NOT_FOUND && result.refusal_cause == 0x1234u, 53);
        TaskExit(73);
    }
    check(TrapTakeV2(&result) == 0 && exact_copy(&result.trap) && result.refusal_cause == 0x101u, 54);
    check(TrapTake(&result.trap) == KERR_NOT_FOUND && DeviceFaultStrict(0) == 1, 55);
    TaskExit(72);
}

static void arm(KDeviceTrapGuard *guard, uint32_t address)
{
    KTrapGuard old_guard;
    uint32_t recovery = guard->recovery_entry;

    old_guard.pc = guard->pc;
    old_guard.recovery_entry = guard->recovery_entry;
    old_guard.reason_mask = 1u << KTRAP_DEVICE_REFUSAL;
    check(TrapGuard(&old_guard) == KERR_INVALID, 56);
    guard->fault_address = IRQ_ACK_REG;
    check(TrapGuardDevice(guard) == KERR_INVALID, 57);
    guard->fault_address = address;
    guard->pc -= 4u;
    check(TrapGuardDevice(guard) == KERR_INVALID, 58);
    guard->pc += 4u;
    guard->recovery_entry = guard->pc - 4u;
    check(TrapGuardDevice(guard) == KERR_INVALID, 64);
    guard->recovery_entry = recovery;
    check(TrapGuardDevice(guard) == 0 && TrapGuardDevice(guard) == KERR_BUSY, 59);
}

int main(int argc, char **argv)
{
    KDeviceTrapGuard guard;
    void (*leaf)(void) = &fault_leaf;
    uint32_t address = RAM_SIZE_REG;
    bool opcode_case;

    if (argc == 1) {
        return interleave();
    }

    opcode_case = strcmp(argv[1], "opcode") == 0;
    if (opcode_case) {
        leaf = &opcode_leaf;
        address = VIDEO_SUBMIT_REG;
    }
    guarded_pc = leaf_pc(leaf, address);
    check(guarded_pc != 0 && fault_state(0, 0, 0, 0, 0), 60);
    flagged_read();
    __builtin_wrctx(LATCH, 0x76543210u);
    guard.pc = guarded_pc;
    guard.recovery_entry = (uint32_t)&recovered;
    if (strcmp(argv[1], "fatal") != 0) {
        arm(&guard, address);
    }
    legacy_copy = strcmp(argv[1], "legacy") == 0;
    check(DeviceFaultStrict(1) == 0, 61);
    if (strcmp(argv[1], "error") == 0) {
        *(volatile uint32_t *)HOLE_REG = 1u;
        return 62;
    }
    if (strcmp(argv[1], "address") == 0) {
        uint32_t patch = TIMER_VALUE_REG;

        memcpy((void *)(guarded_pc - 4u), &patch, sizeof patch);
    }
    if (opcode_case) {
        *(uint16_t *)guarded_pc = 0x0Cu;
    }
    Print("STRICT-PC %08x\n", guarded_pc);
    if (strcmp(argv[1], "locked") == 0) {
        __builtin_di();
    }
    leaf();
    return 63;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
