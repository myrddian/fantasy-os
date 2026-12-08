/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:strings"
import "core:testing"
import "cons32:microcode"

// The depth syntax of ADR 0033: DEEP as an L operand, DEEP and XCHG as destinations, with a
// fixed depth suffix .0 to .62 or none for the operand latch (A field 255).
@(test)
deep_operands :: proc(t: ^testing.T) {
	buffer: [microcode.FORMAT_BUFFER_SIZE]byte
	source := "PASS_L DEEP ZERO -> TOS PUSH NATIVE\nPASS_L NOS ZERO -> XCHG.1 NATIVE\n" +
		"PASS_L TOS ZERO -> DEEP POP NATIVE\nADD DEEP.7 TOS -> A5"
	program, diagnostic := assemble(source)
	testing.expect_value(t, diagnostic.message, "")
	// Hand-encoded: L DEEP 3 at bit 39, the depth in A_ADDR at bit 31, DEST DEEP 30, XCHG 31.
	testing.expect_value(t, program.control[0], 0x400001FFC2104000)
	testing.expect_value(t, program.control[1], 0x40000100C21F0000)
	testing.expect_value(t, program.control[2], 0x400000FFC21E8000)
	testing.expect_value(t, program.control[3], 0x00000583CD050000)
	lines := strings.split_lines(source, context.temp_allocator)
	for line, index in lines {
		testing.expect_value(t, microcode.format(program.control[index], buffer[:]), line)
	}
}

@(test)
deep_rejections :: proc(t: ^testing.T) {
	cases := [?][2]string {
		{"PASS_L DEEP.63 ZERO -> TOS", "Invalid depth"},
		{"PASS_L DEEP.2 ZERO -> XCHG.3", "Conflicting depths"},
		{"PASS_L DEEP ZERO -> XCHG.1", "Conflicting depths"},
		{"PASS_L A1 ZERO -> DEEP", "A depth cannot combine"},
		{"PASS_L DEEP NEXT_WORD -> TOS", "A depth cannot combine"},
		{"PASS_L DEEP ZERO -> XCHG POP", "XCHG cannot combine"},
		{"PASS_L TOS ZERO -> DEEP.3 PUSH", "DEEP cannot combine with PUSH"},
	}
	for entry in cases {
		_, diagnostic := assemble(entry[0])
		testing.expectf(t, strings.contains(diagnostic.message, entry[1]), "%q: %q", entry[0],
		                diagnostic.message)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
