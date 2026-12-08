/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native

// The host ELF symbol reader needs the same stock instruction boundaries as the linker.
packed_text_starts :: proc(code: []byte) -> ([]bool, bool) {
	if len(code) % SLOT_BYTES != 0 {
		return nil, false
	}
	starts := make([]bool, len(code) / SLOT_BYTES, context.temp_allocator)
	targets := make([]bool, len(starts), context.temp_allocator)
	for pc := 0; pc < len(code); {
		instruction, error := decode_v6(code, pc)
		if error != .Valid || !stock_opcode(instruction.op) {
			return nil, false
		}
		starts[pc / SLOT_BYTES] = true
		if instruction.size == SLOT_BYTES && operand_kind(instruction.op) == .Address {
			if u64(instruction.operand) >= u64(len(code)) {
				return nil, false
			}
			targets[int(instruction.operand) / SLOT_BYTES] = true
		}
		pc += instruction.size
	}
	for required, index in targets {
		if required && !starts[index] {
			return nil, false
		}
	}
	return starts, true
}

packed_text_start :: proc(starts: []bool, offset: u32) -> bool {
	return offset % SLOT_BYTES == 0 && u64(offset / SLOT_BYTES) < u64(len(starts)) &&
	       starts[int(offset / SLOT_BYTES)]
}

packed_text_operand :: proc(code: []byte, starts: []bool, offset: u32) -> (Opcode, bool) {
	if offset < SLOT_BYTES || !packed_text_start(starts, offset - SLOT_BYTES) {
		return {}, false
	}
	instruction, error := decode_v6(code, int(offset - SLOT_BYTES))
	return instruction.op, error == .Valid && instruction.size == LONG_BYTES
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
