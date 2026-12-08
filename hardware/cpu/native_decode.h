/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_NATIVE_DECODE_H
#define CONS32_NATIVE_DECODE_H

#include <stdbool.h>
#include <stdint.h>

#define NATIVE_SLOT_BYTES UINT32_C(2)
#define NATIVE_LONG_BYTES UINT32_C(6)
#define NATIVE_LAST_OPCODE UINT32_C(0xfd)
/* ADR 0033: a stack depth operand beyond the buffer's reach dispatches the far entry. */
#define NATIVE_NEAR_DEPTH UINT32_C(62)
#define NATIVE_FAR_DISPATCH UINT32_C(0x200)

typedef struct {
    uint32_t opcode, length, operand;
    bool has_operand;
} NativeInstruction;

/* A valid long header supplies its opcode and length. Fetch supplies its two operand slots. */
bool native_decode_header(uint32_t slot, uint32_t pc, NativeInstruction *instruction);
bool native_operand_opcode(uint32_t opcode);

/* The dispatch entry of an admitted instruction: its opcode, or the far entry 0x200 + opcode
 * for PICK, XCH or PUT with a depth above NATIVE_NEAR_DEPTH. */
uint32_t native_dispatch_index(const NativeInstruction *instruction);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
