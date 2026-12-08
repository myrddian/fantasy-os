/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include "../compiler/elf_text.h"

/* The crash record's backtrace (spec/abi/kernel-v1.md#crash-record). Compiled functions whose
 * locals all live on the data stack have no frame (ADR 0034), so the FP chain skips their callers.
 * Every CALL still pushes its return address, so the walk scans the task's return stack from RSP
 * up instead. Where FP names a frame, its saved FP and return address are taken as they are and
 * the walk follows the chain. Any other word counts when it points just after a CALL or CALLI in
 * the kernel image or a program's code block. A frame's own locals can in principle hold such a
 * word, so an entry found by the scan is very likely, not certainly, a return address. */

#define LONG_PREFIX 0xFEu /* the header byte of a long-form instruction (spec/isa/native-v6.md) */

extern char __bss_start[];

/* The bytes from address - before up to address lie in the kernel image or one program's code. */
static bool in_code(uint32_t address, uint32_t before)
{
    Task *owner;

    if (address < before) {
        return false;
    }
    if (address - before >= (uint32_t)__kernel_start && address < (uint32_t)__bss_start) {
        return true;
    }
    owner = task_owner_of(address - before, NULL);
    return owner != NULL && task_owner_of(address - 1u, NULL) == owner;
}

/* address follows `CALL s` or `CALLI` (2 bytes) or `CALL.long` (6). */
static bool return_address(uint32_t address)
{
    const uint8_t *p = (const uint8_t *)address;

    if (address % 2u != 0 || !in_code(address, 2u)) {
        return false;
    }
    return p[-2] == OP_CALL || (p[-2] == OP_CALLI && p[-1] == 0) ||
           (in_code(address, 6u) && p[-6] == LONG_PREFIX && p[-5] == OP_CALL);
}

/* Called with the lock held. Returns the number of addresses stored, innermost first. */
uint32_t trap_backtrace(uint32_t slot, uint32_t rsp, uint32_t fp, uint32_t *out)
{
    uint32_t limit = slot_return_limit(slot);
    uint32_t base = limit + SLOT_SIZE;
    uint32_t count = 0;
    uint32_t at = rsp;

    if (rsp < limit || rsp > base || rsp % 4u != 0) {
        return 0;
    }
    while (count < BACKTRACE_MAX && at <= base - 4u) {
        const uint32_t *word = (const uint32_t *)at;

        if (at == fp && fp <= base - 8u) {
            out[count++] = word[1];
            fp = word[0] > fp ? word[0] : 0;
            at += 8u;
            continue;
        }
        if (return_address(word[0])) {
            out[count++] = word[0];
        }
        at += 4u;
    }
    return count;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
