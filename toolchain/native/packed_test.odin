/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native_tool

import "core:bytes"
import "core:strings"
import "core:testing"
import "cons32:native"

@(test)
mixed_code_data_aligns_before_label :: proc(t: ^testing.T) {
	source := `.version 6
NOP
LIT.long 0x12345678
JMP target
table:
alias: .word target
target: HALT
JMP.short 0x10
LIT table
LIT alias
`
	image, error := assemble(source, context.allocator)
	defer delete(image)
	testing.expect_value(t, error.message, "")
	want := [?]byte{
		'C', '3', '2', 'N', 6, 0, 0, 0,
		0x43, 0, 0xFE, 0x01, 0x78, 0x56, 0x34, 0x12,
		0x0E, 3, 0xFF, 0xFF, 16, 0, 0, 0, 0, 0,
		0x0E, 0xFE, 0xFE, 0x01, 12, 0, 0, 0, 0xFE, 0x01, 12, 0, 0, 0,
	}
	testing.expect(t, bytes.equal(image, want[:]))
}

@(test)
packed_disassembly_round_trips_invalid_bytes :: proc(t: ^testing.T) {
	source := `.version 6
.half 0xFE0E
.half 0x0EFE
.half 0x0001
.half 0x0000
.half 0x1339
.half 0x39FE
.half 19
.half 0
.half 0x01FE
.half 0xABCD
`
	image, error := assemble(source, context.allocator)
	defer delete(image)
	if !testing.expect_value(t, error.message, "") {
		return
	}

	text := strings.builder_make(context.temp_allocator)
	strings.write_string(&text, ".version 6\n")
	code, _ := native.unpack(image)
	for pc := 0; pc < len(code); {
		buffer: [96]byte
		line, size := native.disassemble_v6(code, pc, 0, buffer[:])
		if !testing.expect(t, size > 0) {
			return
		}
		strings.write_string(&text, line)
		pc += size
	}
	printed := strings.to_string(text)
	testing.expect(t, strings.contains(printed, ".half 0xFE0E ; 00000000"))
	testing.expect(t, strings.contains(printed, ".half 0x0001 ; 00000004"))
	testing.expect(t, strings.contains(printed, ".half 0x1339 ; 00000008"))
	testing.expect(t, strings.contains(printed, ".half 0x0013 ; 0000000C"))
	testing.expect(t, strings.contains(printed, ".half 0xABCD ; 00000012"))
	testing.expect(t, !strings.contains(printed, "JMP"))
	recreated, rebuild_error := assemble(printed, context.allocator)
	defer delete(recreated)
	testing.expect_value(t, rebuild_error.message, "")
	testing.expect(t, bytes.equal(image, recreated))
}

@(test)
relaxation_revisits_an_earlier_branch :: proc(t: ^testing.T) {
	text := strings.builder_make(context.temp_allocator)
	strings.write_string(&text, "JMP done\nJZ done\n")
	for _ in 0..<125 {
		strings.write_string(&text, "NOP\n")
	}
	strings.write_string(&text, "done: HALT\n")
	image, error := assemble(strings.to_string(text), context.allocator)
	defer delete(image)
	if !testing.expect_value(t, error.message, "") {
		return
	}
	code, _ := native.unpack(image)
	testing.expect_value(t, len(code), 256)
	first := [?]byte{0x0E, 126, 0x0F, 125}
	testing.expect(t, bytes.equal(code[:4], first[:]))
}

@(test)
packed_assembly_refuses_legacy_and_unrepresentable_forms :: proc(t: ^testing.T) {
	bad := [?]string{
		".version 5.1\nHALT\n",
		".version 6\n",
		"LIT.short 128\n",
		"LDL.short -1028\n",
		"ADD.long\n",
		"JMP.short 0x102\n",
		"CALL.long 3\n",
		"RDCTX.long 19\n",
		".half 0x10000\n",
		".word missing\n",
		"LIT.short here\nhere: HALT\n",
	}
	for source in bad {
		image, error := assemble(source, context.allocator)
		defer delete(image)
		testing.expect(t, error.message != "")
		testing.expect(t, image == nil)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
