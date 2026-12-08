/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:testing"
import "cons32:microcode"

@(test)
indexed_context_and_dispatch_replacement :: proc(t: ^testing.T) {
	source := ".dispatch 4 original\noriginal: HALT\n.redispatch 4 updated\n" +
		"updated: PASS_M A18 CTX FLAGS\nPASS_M A14 TOS -> CTX POP NATIVE"
	program, diagnostic := assemble(source)
	testing.expect_value(t, diagnostic.message, "")
	testing.expect_value(t, program.dispatch[4], 1)
	testing.expect_value(t, program.control[1], 0x0000020978000400)
	testing.expect_value(t, program.control[2], 0x400002074E1D8000)
	image := microcode.image_bytes(&program)
	_, decoded := microcode.read_image(image[:])
	testing.expect(t, decoded)

	for text in ([?]string{
		".redispatch 4 0\nHALT",
		"PASS_L A18 CTX FLAGS",
		"PASS_M A18 CTX STOREB",
		"PASS_M A18 ZERO -> CTX",
		"PASS_M A11 CTX -> CTX",
		"PASS_M A10 CTX",
	}) {
		_, invalid := assemble(text)
		testing.expectf(t, invalid.message != "", "accepted %s", text)
	}
}

@(test)
clock_context_selectors :: proc(t: ^testing.T) {
	for text in ([?]string{
		"PASS_M A15 CTX -> TOS PUSH NATIVE",
		"PASS_M A16 CTX -> TOS PUSH NATIVE",
		"PASS_M A17 CTX -> TOS PUSH NATIVE",
		"PASS_M A17 TOS -> CTX POP NATIVE",
	}) {
		_, valid := assemble(text)
		testing.expect_value(t, valid.message, "")
	}
	for text in ([?]string{
		"PASS_M A15 TOS -> CTX POP NATIVE",
		"PASS_M A16 TOS -> CTX POP NATIVE",
		"PASS_M A20 CTX -> TOS PUSH NATIVE",
	}) {
		_, invalid := assemble(text)
		testing.expectf(t, invalid.message != "", "accepted %s", text)
	}
}

@(test)
fault_pc_encoding :: proc(t: ^testing.T) {
	program, diagnostic := assemble("PASS_M A0 FAULT_PC -> A10")
	testing.expect_value(t, diagnostic.message, "")
	testing.expect_value(t, program.control[0], 0x000002007D0A0000)
	buffer: [microcode.FORMAT_BUFFER_SIZE]byte
	testing.expect_value(t, microcode.format(program.control[0], buffer[:]), "PASS_M A0 FAULT_PC -> A10")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
