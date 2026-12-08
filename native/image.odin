/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native

import "core:encoding/endian"
import "core:fmt"

// Packed images carry the v6 marker and three reserved zero bytes.
HEADER_V6 :: "C32N\x06\x00\x00\x00"
VERSION_V6 :: 6
HEADER_BYTES :: len(HEADER_V6)
MAX_CODE_BYTES_V6 :: 0x0FE00000 // maximum 256 MiB RAM, less 2 MiB for the stacks
MAX_IMAGE_BYTES :: HEADER_BYTES + MAX_CODE_BYTES_V6
// Images end below the default data stack at the top of RAM less the stack reservation.
V4_STACK_BYTES :: 0x00200000

Opcode :: enum u32 {
	HALT, LIT, DUP, DROP, SWAP, ADD, SUB, AND, OR, XOR, EQ, ULT,
	LOAD, STORE, JMP, JZ, CALL, RET, CONS, CAR, CDR, TAG, FIX, UNFIX,
	// Native ISA v2, opcodes 18-3B.
	LOADB, LOADBS, STOREB, LOADH, LOADHS, STOREH, SHL, SHR, SAR, MUL, DIV, MOD, DIVU, MODU,
	NEG, NOT, LT, GT, LE, OVER, ROT, PICK, CALLI, JMPI, ENTER, LEAVE, LDL, STL, LEAL,
	EI, DI, IRET, SETIVEC, RDCTX, WRCTX, SPILL,
	// Native ISA v3, opcode 3C.
	SETTVEC,
	// Native ISA v5, opcode 3D.
	PAIRSET,
	// Native ISA v5.1, opcodes 3E–42.
	MOVEW, MOVEB, FILLW, FILLB, OUTW,
	NOP,
	WAITIRQ = 0x45,
	// The rectangle operations of ADR 0029, opcodes 46–48.
	MOVER, FILLR, MOVEK,
	// The stack exchanges of ADR 0033, opcodes 49 and 4A.
	XCH, PUT,
	STACKROOM, LIVEPAIR,
}

#assert(u32(Opcode.LOADB) == 0x18 && u32(Opcode.SPILL) == 0x3B && u32(Opcode.SETTVEC) == 0x3C)
#assert(u32(Opcode.PAIRSET) == 0x3D && u32(Opcode.MOVEW) == 0x3E && u32(Opcode.OUTW) == 0x42)
#assert(u32(Opcode.MOVER) == 0x46 && u32(Opcode.MOVEK) == 0x48)
#assert(u32(Opcode.XCH) == 0x49 && u32(Opcode.PUT) == 0x4A)

stock_opcode :: proc(op: Opcode) -> bool {
	return op <= .NOP || (op >= .WAITIRQ && op <= .LIVEPAIR)
}

// Literal operands take any 32-bit word, Address operands a branch target and Context
// operands an RDCTX or WRCTX register code.
Operand :: enum {None, Literal, Address, Context}

Instruction :: struct {
	op:      Opcode,
	operand: u32,
	size:    int,
}

Validation :: enum {Valid, Image_Size, Opcode, Missing_Operand}

operand_kind :: proc(op: Opcode) -> Operand {
	#partial switch op {
	case .LIT, .PICK, .XCH, .PUT, .ENTER, .LDL, .STL, .LEAL:
		return .Literal
	case .JMP, .JZ, .CALL:
		return .Address
	case .RDCTX, .WRCTX:
		return .Context
	case:
		return .None
	}
}

context_code_valid :: proc(op: Opcode, code: u32) -> bool {
	if op == .RDCTX {
		return code <= 18
	}
	return code <= 7 || (11 <= code && code <= 14) || code == 17
}

context_code_range :: proc(op: Opcode) -> string {
	return "0 to 18" if op == .RDCTX else "0 to 7, 11 to 14 or 17"
}

word_at :: proc(code: []byte, offset: int) -> u32 {
	value, _ := endian.get_u32(code[offset:offset + 4], .Little)
	return value
}

version_name :: proc(version: int) -> string {
	return fmt.tprintf("%d", version)
}

// Returns the code and packed image version. An unrecognized header returns version 0.
unpack :: proc(image: []byte) -> (code: []byte, version: int) {
	if len(image) < HEADER_BYTES || string(image[:HEADER_BYTES]) != HEADER_V6 {
		return nil, 0
	}
	return image[HEADER_BYTES:], VERSION_V6
}

validate_v6 :: proc(code: []byte, max_code_bytes := MAX_CODE_BYTES_V6) -> Validation {
	if len(code) == 0 || len(code) > max_code_bytes || len(code) % 2 != 0 {
		return .Image_Size
	}
	return .Valid
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
