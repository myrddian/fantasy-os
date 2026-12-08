/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x7A900009
// stacks: any
// asm-seq: LIT trap_frame | LIT on_trap | SETTVEC
// A C trap handler (spec/lang/c-builtins-v1.md#trap-handler, spec/isa/native-v3.md). main
// writes the trap stack into the frame, installs the frame and on_trap with __builtin_settvec
// and divides by zero. Delivery stores the trap in the frame and starts on_trap on the trap
// stack, an ordinary C function whose ENTER builds its frame there. It checks the frame and
// halts through exit with 0x7A900000 | REASON, so reason 9 (divide by zero) gives 0x7A900009.
// The halt is on the trap stack, hence stacks: any.
#include <stdint.h>
#include <stdlib.h>

#define WORDS 64

uint32_t trap_frame[19] = { 1 };
static uint32_t trap_data[WORDS];
static uint32_t trap_return[WORDS];
volatile int zero;

void on_trap(void)
{
    if (trap_frame[0] != 1) {
        exit(0xBAD1);
    }
    if (trap_frame[11] != 0) {
        exit(0xBAD2); /* IE at the trap */
    }
    if (trap_frame[6] < 0x00F00000u || trap_frame[6] >= 0x01000000u) {
        exit(0xBAD3); /* FP, main's frame, lies on main's return stack */
    }
    exit((int)(0x7A900000u | trap_frame[1]));
}

int main(void)
{
    trap_frame[0] = 0;
    trap_frame[13] = (uint32_t)&trap_data[0];
    trap_frame[14] = (uint32_t)&trap_data[WORDS];
    trap_frame[15] = (uint32_t)&trap_data[WORDS];
    trap_frame[16] = (uint32_t)&trap_return[0];
    trap_frame[17] = (uint32_t)&trap_return[WORDS];
    trap_frame[18] = (uint32_t)&trap_return[WORDS];
    __builtin_settvec(trap_frame, on_trap);
    return 100 / zero;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
