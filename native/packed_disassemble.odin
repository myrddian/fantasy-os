/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native

import "core:fmt"
import "core:reflect"

// One packed instruction as display parts. A raw encoding carries its first slot and span.
Instruction_Text :: struct {
	op:       Opcode,
	mnemonic: string,
	operand:  Maybe(u32),
	size:     int,
	valid:    bool,
}

@(private = "file")
renderable :: proc(instruction: Instruction, address: u32) -> bool {
	if !stock_opcode(instruction.op) {
		return false
	}
	kind := operand_kind(instruction.op)
	if kind == .Context && !context_code_valid(instruction.op, instruction.operand) {
		return false
	}
	if kind == .Address {
		if instruction.operand % 2 != 0 {
			return false
		}
		if instruction.size == SLOT_BYTES {
			_, fits := short_extension(instruction.op, instruction.operand, address)
			return fits
		}
	}
	return true
}

@(private = "file")
raw_size :: proc(code: []byte, pc: int, error: Validation, instruction: Instruction) -> int {
	#partial switch error {
	case .Valid:
		return instruction.size
	case .Missing_Operand:
		return (len(code) - pc) &~ 1
	case .Opcode:
		return SLOT_BYTES
	case:
		return 0
	}
}

describe_v6 :: proc(code: []byte, pc: int, base_address: u32) -> Instruction_Text {
	instruction, error := decode_v6(code, pc, base_address)
	if error != .Valid || !renderable(instruction, base_address + u32(pc)) {
		size := raw_size(code, pc, error, instruction)
		if size < SLOT_BYTES {
			return {mnemonic = "??", size = max(0, min(len(code) - pc, 1))}
		}
		return {mnemonic = ".half", operand = u32(half_at(code, pc)), size = size}
	}
	text := Instruction_Text{
		op = instruction.op,
		mnemonic = reflect.enum_string(instruction.op),
		size = instruction.size,
		valid = true,
	}
	if operand_kind(instruction.op) != .None {
		text.operand = instruction.operand
	}
	return text
}

disassemble_v6 :: proc(code: []byte, pc: int, base_address: u32, buffer: []byte) -> (string, int) {
	instruction, error := decode_v6(code, pc, base_address)
	address := base_address + u32(pc)
	if error != .Valid || !renderable(instruction, address) {
		size := raw_size(code, pc, error, instruction)
		written := 0
		for slot := 0; slot < size; slot += SLOT_BYTES {
			line := fmt.bprintf(buffer[written:], ".half 0x%04X ; %08X\n", half_at(code, pc + slot),
			                    address + u32(slot))
			written += len(line)
		}
		return string(buffer[:written]), size
	}
	if operand_kind(instruction.op) == .None {
		return fmt.bprintf(buffer, "%v ; %08X\n", instruction.op, address), SLOT_BYTES
	}
	form := "long" if instruction.size == LONG_BYTES else "short"
	if operand_kind(instruction.op) == .Context {
		return fmt.bprintf(buffer, "%v.%s %d ; %08X\n", instruction.op, form, instruction.operand,
		                   address), instruction.size
	}
	return fmt.bprintf(buffer, "%v.%s 0x%08X ; %08X\n", instruction.op, form, instruction.operand,
	                   address), instruction.size
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
