/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microcode

// Field values follow spec/microcode/format-v1.md, including the ABI v6 IE source and
// destination and the ABI v7 FAULT_ADDRESS and IR_ADDRESS sources and FAULT_VECTOR and
// MRET_CLEAR destinations.
// Enum member names are the assembler tokens.
Seq :: enum u8 {NEXT, JMP, CALL, RET, NATIVE, DISPATCH, HALT, TRAP, WAITIRQ}
Cond :: enum u8 {ALWAYS, Z, NZ, N, NN, C, NC}
Alu_Op :: enum u8 {
	PASS_L, PASS_M, ADD, SUB, AND, OR, XOR, NOT, SHL, SHR, SAR, MUL, EXTRACT, DEPOSIT,
}
// DEEP and the DEEP and XCHG destinations take their depth from the A field (ADR 0033):
// 0 to NEAR_DEPTH, or OPERAND_DEPTH for the decoded operand of the instruction.
L_Source :: enum u8 {A, TOS, NOS, DEEP}
NEAR_DEPTH :: 62
OPERAND_DEPTH :: 255
M_Source :: enum u8 {
	M0, M1, M2, M3, M4, M5, M6, M7, M8, M9, M10, M11, M12, M13, M14, M15,
	ZERO, ONE, FOUR, TOS, NOS, NEXT_WORD, NPC, IR, DSP, RSP, RPOP, IE,
	FAULT_ADDRESS, IR_ADDRESS, CTX, FAULT_PC,
}
Dest_Kind :: enum u8 {NONE, A, M_SPACE}
// The DEST field of a Dest_Kind.M_SPACE microword.
Dest_M :: enum u8 {
	M0, M1, M2, M3, M4, M5, M6, M7, M8, M9, M10, M11, M12, M13, M14, M15,
	TOS, NOS, NPC, DSP, RSP, RPUSH, DS_LIMIT, DS_BASE, RS_LIMIT, RS_BASE, IE, FAULT_VECTOR,
	MRET_CLEAR, CTX, DEEP, XCHG,
}
Stack_Op :: enum u8 {NONE, PUSH, POP, POP2}
Mem_Op :: enum u8 {NONE, LOAD, STORE, LOADB, STOREB}

// One decoded microword. Fields mirror the C Microinstruction: width is 1 to 32 and a zero
// width encodes like 1. Enum fields can hold reserved values so that validate can refuse them.
Micro :: struct {
	seq:       Seq,
	cond:      Cond,
	target:    u16,
	alu:       Alu_Op,
	l:         L_Source,
	a:         u8,
	m:         M_Source,
	dest_kind: Dest_Kind,
	dest:      u8,
	stack:     Stack_Op,
	mem:       Mem_Op,
	flags:     bool,
	position:  u8,
	width:     u8,
}

effective_width :: proc(m: Micro) -> int {
	return int(m.width) if m.width != 0 else 1
}

// Packs the fields into the 64-bit microword. It does not validate.
encode :: proc(m: Micro) -> u64 {
	word := u64(u8(m.seq) & 15) << 60 | u64(u8(m.cond) & 7) << 57 | u64(m.target & 4095) << 45
	word |= u64(u8(m.alu) & 15) << 41 | u64(u8(m.l) & 3) << 39 | u64(m.a) << 31
	word |= u64(u8(m.m) & 31) << 26 | u64(u8(m.dest_kind) & 3) << 24 | u64(m.dest) << 16
	word |= u64(u8(m.stack) & 3) << 14 | u64(u8(m.mem) & 7) << 11 | u64(m.position & 31) << 5
	word |= u64(effective_width(m) - 1) & 31
	if m.flags {
		word |= 1 << 10
	}
	return word
}

// Unpacks a microword. It accepts exactly the words the C cons32_decode accepts.
decode :: proc(word: u64) -> (Micro, bool) {
	m := Micro {
		seq       = Seq((word >> 60) & 15),
		cond      = Cond((word >> 57) & 7),
		target    = u16((word >> 45) & 4095),
		alu       = Alu_Op((word >> 41) & 15),
		l         = L_Source((word >> 39) & 3),
		a         = u8((word >> 31) & 255),
		m         = M_Source((word >> 26) & 31),
		dest_kind = Dest_Kind((word >> 24) & 3),
		dest      = u8((word >> 16) & 255),
		stack     = Stack_Op((word >> 14) & 3),
		mem       = Mem_Op((word >> 11) & 7),
		flags     = (word >> 10) & 1 != 0,
		position  = u8((word >> 5) & 31),
		width     = u8(word & 31) + 1,
	}
	if validate(m) != "" {
		return {}, false
	}
	return m, true
}

// Applies the format-v1 decode validity rules. It returns "" for a valid microword and
// otherwise a message naming the violation.
validate :: proc(m: Micro) -> string {
	if message := validate_sequencing(m); message != "" {
		return message
	}
	return validate_fields(m)
}

validate_sequencing :: proc(m: Micro) -> string {
	switch {
	case m.seq > .WAITIRQ || m.cond > .NC:
		return "Reserved sequencing or condition value"
	case m.cond != .ALWAYS && m.seq == .NEXT:
		return "A condition requires a sequencing clause"
	case m.target > 4095:
		return "Target exceeds 4095"
	}
	switch m.seq {
	case .HALT:
		if encode(m) != HALT_WORD {
			return "HALT cannot combine with other clauses"
		}
	case .WAITIRQ:
		if encode(m) != WAIT_IRQ_WORD {
			return "WAITIRQ cannot combine with other clauses"
		}
	case .RET, .NATIVE:
		if m.target != 0 {
			return "RET and NATIVE take no target"
		}
	case .TRAP:
		if m.target > 255 {
			return "TRAP reason exceeds 255"
		}
	case .DISPATCH:
		if m.target > 1023 || effective_width(m) > 10 {
			return "Invalid dispatch base or width"
		}
		if m.alu == .EXTRACT || m.alu == .DEPOSIT || m.mem != .NONE {
			return "DISPATCH cannot combine with EXTRACT, DEPOSIT or a memory operation"
		}
	case .NEXT, .JMP, .CALL:
	}
	return ""
}

indexed_context_valid :: proc(m: Micro, writes: bool) -> bool {
	if m.alu != .PASS_M || m.l != .A || m.mem != .NONE || m.m == .RPOP ||
	   (writes && m.m == .CTX) ||
	   (m.dest_kind == .M_SPACE && Dest_M(m.dest) == .RPUSH) {
		return false
	}
	if writes {
		return (11 <= m.a && m.a <= 14) || m.a == 17
	}
	return 11 <= m.a && m.a <= 19
}

validate_fields :: proc(m: Micro) -> string {
	reserved_m := m.m > .FAULT_PC
	if m.alu > .DEPOSIT || m.l > .DEEP || reserved_m || m.dest_kind > .M_SPACE || m.mem > .STOREB {
		return "Reserved field value"
	}
	if m.stack > .POP2 {
		return "Reserved stack value"
	}
	reserved_dest := m.dest_kind == .M_SPACE && Dest_M(m.dest) > .XCHG
	if (m.dest_kind == .NONE && m.dest != 0) || reserved_dest {
		return "Invalid destination"
	}
	if message := validate_deep(m); message != "" {
		return message
	}
	writes_context := m.dest_kind == .M_SPACE && Dest_M(m.dest) == .CTX
	if (m.m == .CTX || writes_context) && !indexed_context_valid(m, writes_context) {
		return "Invalid indexed context operation"
	}
	width := effective_width(m)
	bitfield := m.alu == .EXTRACT || m.alu == .DEPOSIT || m.seq == .DISPATCH
	if bitfield ? int(m.position) + width > 32 : (m.position != 0 || width != 1) {
		return "Invalid bit field"
	}
	rpush := m.dest_kind == .M_SPACE && Dest_M(m.dest) == .RPUSH
	users := int(m.mem != .NONE) + int(m.m == .RPOP) + int(rpush)
	if users > 1 {
		return "Conflicting bus users"
	}
	if users == 1 && (m.seq == .TRAP || m.seq == .DISPATCH || m.m == .NEXT_WORD) {
		return "A bus transaction cannot combine with TRAP, DISPATCH or NEXT_WORD"
	}
	dsp_dest := m.dest_kind == .M_SPACE && (Dest_M(m.dest) == .DSP || Dest_M(m.dest) == .DS_BASE)
	if dsp_dest && m.stack != .NONE {
		return "A DSP or DS_BASE destination cannot combine with a stack operation"
	}
	return ""
}

// Whether the microword names a depth: a DEEP operand or a DEEP or XCHG destination.
names_depth :: proc(m: Micro) -> bool {
	deep_dest := m.dest_kind == .M_SPACE && (Dest_M(m.dest) == .DEEP || Dest_M(m.dest) == .XCHG)
	return m.l == .DEEP || deep_dest
}

validate_deep :: proc(m: Micro) -> string {
	if !names_depth(m) {
		return ""
	}
	if m.a > NEAR_DEPTH && m.a != OPERAND_DEPTH {
		return "Depth exceeds the near reach"
	}
	if m.l == .A || m.m == .CTX || (m.a == OPERAND_DEPTH && m.m == .NEXT_WORD) {
		return "A depth cannot combine with an A operand, CTX or an operand NEXT_WORD"
	}
	if m.dest_kind == .M_SPACE && Dest_M(m.dest) == .XCHG && m.stack != .NONE {
		return "XCHG cannot combine with a stack operation"
	}
	if m.dest_kind == .M_SPACE && Dest_M(m.dest) == .DEEP && m.stack == .PUSH {
		return "DEEP cannot combine with PUSH"
	}
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
