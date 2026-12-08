/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native

import "core:encoding/endian"

SLOT_BYTES :: 2
LONG_BYTES :: 6
LONG_PREFIX :: 0xFE
ILLEGAL_SLOT :: 0xFFFF

#assert(u32(Opcode.NOP) == 0x43)

half_at :: proc(code: []byte, offset: int) -> u16 {
	value, _ := endian.get_u16(code[offset:][:SLOT_BYTES], .Little)
	return value
}

// A valid decode describes the architectural instruction, including custom opcodes and operands
// whose values might trap in their handler. It makes no assumptions about the dispatch table.
decode_v6 :: proc(code: []byte, offset: int, base_address: u32 = 0) -> (Instruction, Validation) {
	if offset < 0 || offset > len(code) - SLOT_BYTES || (base_address + u32(offset)) % 2 != 0 {
		return {}, .Image_Size
	}
	low := code[offset]
	extension := code[offset + 1]
	if low == LONG_PREFIX {
		op := Opcode(extension)
		if operand_kind(op) == .None {
			return {}, .Opcode
		}
		if offset > len(code) - LONG_BYTES {
			return {}, .Missing_Operand
		}
		return {op, word_at(code, offset + SLOT_BYTES), LONG_BYTES}, .Valid
	}
	op := Opcode(low)
	if low == 0xFF || (operand_kind(op) == .None && extension != 0) {
		return {}, .Opcode
	}
	return {op, short_value(op, extension, base_address + u32(offset)), SLOT_BYTES}, .Valid
}

@(private = "file")
short_value :: proc(op: Opcode, extension: u8, address: u32) -> u32 {
	#partial switch op {
	case .LIT:
		return u32(i32(i8(extension)))
	case .JMP, .JZ, .CALL:
		return address + SLOT_BYTES + u32(2 * i32(i8(extension)))
	case .ENTER:
		return 4 * u32(extension)
	case .LDL, .STL, .LEAL:
		return u32(-4 * (i32(extension) + 1))
	case .PICK, .XCH, .PUT, .RDCTX, .WRCTX:
		return u32(extension)
	}
	return 0
}

// Tests representability without modular address wrap, for assembly and ordinary tool layouts.
short_extension :: proc(op: Opcode, operand, address: u32) -> (u8, bool) {
	signed := i32(operand)
	#partial switch op {
	case .LIT:
		return u8(signed), -128 <= signed && signed <= 127
	case .JMP, .JZ, .CALL:
		delta := i64(operand) - (i64(address) + SLOT_BYTES)
		return u8(delta / 2), delta % 2 == 0 && -256 <= delta && delta <= 254
	case .ENTER:
		return u8(operand / 4), operand <= 1020 && operand % 4 == 0
	case .LDL, .STL, .LEAL:
		return u8((-i64(signed) / 4) - 1), -1024 <= signed && signed <= -4 && signed % 4 == 0
	case .PICK, .XCH, .PUT, .RDCTX, .WRCTX:
		return u8(operand), operand <= 255
	}
	return 0, false
}

// Writes only after checking that the requested form is representable and the slice fits.
encode_v6 :: proc(dst: []byte, op: Opcode, operand, address: u32, size: int) -> bool {
	if size != SLOT_BYTES && size != LONG_BYTES || len(dst) < size || address % 2 != 0 || !stock_opcode(op) {
		return false
	}
	kind := operand_kind(op)
	if kind == .Address && operand % 2 != 0 ||
	   kind == .Context && !context_code_valid(op, operand) {
		return false
	}
	extension: u8
	if kind == .None {
		if size != SLOT_BYTES {
			return false
		}
	} else if size == LONG_BYTES {
		dst[0], dst[1] = LONG_PREFIX, u8(op)
		endian.put_u32(dst[SLOT_BYTES:LONG_BYTES], .Little, operand)
		return true
	} else {
		fits: bool
		extension, fits = short_extension(op, operand, address)
		if !fits {
			return false
		}
	}
	dst[0], dst[1] = u8(op), extension
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
