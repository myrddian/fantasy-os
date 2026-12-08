/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microcode

import "core:fmt"
import "core:reflect"
import "core:strings"

// Longest canonical source line is well under this many bytes.
FORMAT_BUFFER_SIZE :: 160

// Renders a microword as canonical source (format-v1 trace format) into buffer and returns
// the text, which aliases buffer. It returns "" for an invalid word. A buffer shorter than
// FORMAT_BUFFER_SIZE may truncate the text.
format :: proc(word: u64, buffer: []byte) -> string {
	m, valid := decode(word)
	if !valid {
		return ""
	}
	builder := strings.builder_from_bytes(buffer)
	if word == HALT_WORD {
		strings.write_string(&builder, "HALT")
	} else {
		write_clauses(&builder, m)
	}
	return strings.to_string(builder)
}

write_clauses :: proc(b: ^strings.Builder, m: Micro) {
	plain := m.dest_kind == .NONE && !m.flags && m.stack == .NONE && m.mem == .NONE && m.seq == .NEXT
	default_datapath := m.alu == .PASS_L && m.l == .A && m.a == 0 && (m.m == .ZERO || m.seq == .DISPATCH)
	if !default_datapath || plain {
		write_datapath(b, m)
	}
	switch m.dest_kind {
	case .A:
		write_clause(b, "-> A%d", int(m.dest))
	case .M_SPACE:
		write_clause(b, "-> %s", reflect.enum_string(Dest_M(m.dest)))
		write_depth(b, m, Dest_M(m.dest) == .DEEP || Dest_M(m.dest) == .XCHG)
	case .NONE:
	}
	if m.flags {
		write_clause(b, "FLAGS")
	}
	if m.stack != .NONE {
		write_clause(b, "%s", reflect.enum_string(m.stack))
	}
	if m.mem != .NONE {
		write_clause(b, "%s", reflect.enum_string(m.mem))
	}
	if m.cond != .ALWAYS {
		write_clause(b, "IF %s", reflect.enum_string(m.cond))
	}
	write_sequencing(b, m)
}

write_datapath :: proc(b: ^strings.Builder, m: Micro) {
	write_clause(b, "%s", reflect.enum_string(m.alu))
	if m.l == .A {
		fmt.sbprintf(b, " A%d", int(m.a))
	} else {
		fmt.sbprintf(b, " %s", reflect.enum_string(m.l))
		write_depth(b, m, m.l == .DEEP)
	}
	fmt.sbprintf(b, " %s", reflect.enum_string(m.m))
	if m.alu == .EXTRACT || m.alu == .DEPOSIT {
		fmt.sbprintf(b, " %d %d", int(m.position), effective_width(m))
	}
}

// A fixed depth is written as a suffix, DEEP.2 or XCHG.1. The operand depth has none.
write_depth :: proc(b: ^strings.Builder, m: Micro, names: bool) {
	if names && m.a != OPERAND_DEPTH {
		fmt.sbprintf(b, ".%d", int(m.a))
	}
}

write_sequencing :: proc(b: ^strings.Builder, m: Micro) {
	switch m.seq {
	case .NEXT, .HALT:
	case .JMP, .CALL:
		write_clause(b, "%s 0x%03X", reflect.enum_string(m.seq), int(m.target))
	case .RET, .NATIVE, .WAITIRQ:
		write_clause(b, "%s", reflect.enum_string(m.seq))
	case .TRAP:
		write_clause(b, "TRAP %d", int(m.target))
	case .DISPATCH:
		write_clause(
			b,
			"DISPATCH %s %d %d 0x%X",
			reflect.enum_string(m.m),
			int(m.position),
			effective_width(m),
			int(m.target),
		)
	}
}

// Appends one clause, separated from the previous one by a single space.
write_clause :: proc(b: ^strings.Builder, format_string: string, args: ..any) {
	if len(b.buf) > 0 {
		strings.write_byte(b, ' ')
	}
	fmt.sbprintf(b, format_string, ..args)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
