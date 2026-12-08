/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:os"
import "core:strings"
import "core:testing"
import "cons32:microcode"

// Hand-encoded with the format-v1 bit table in tests/components (cpu_sequencer_test.c and
// cpu_bus_test.c) through its test-only mw() encoder.
DISPATCH_WORDS :: [8]u64 {
	0x0000020046000000,
	0x5004000000000000,
	0x6000000000000000,
	0x2000E00040000000,
	0x0000060144000400,
	0x1400400040000000,
	0x6000000000000000,
	0x3000040145020000,
}

MEMORY_WORDS :: [6]u64 {
	0x0000020049000000,
	0x00000E00C2000000,
	0x0000000000001000,
	0x0000040044002000,
	0x0000000041020800,
	0x6000000000000000,
}

assemble_file_text :: proc(path: string) -> string {
	data, error := os.read_entire_file(path, context.temp_allocator)
	if error != nil {
		return ""
	}
	return string(data)
}

expect_words :: proc(t: ^testing.T, path: string, expected: []u64) {
	program, diagnostic := assemble(assemble_file_text(path))
	testing.expectf(t, diagnostic.message == "", "%s: line %d: %s", path, diagnostic.line, diagnostic.message)
	for word, index in expected {
		testing.expectf(t, program.control[index] == word, "%s word %d: got %016X want %016X",
		                path, index, program.control[index], word)
	}
	for index in len(expected)..<microcode.WORD_COUNT {
		if program.control[index] != microcode.HALT_WORD {
			testing.expectf(t, false, "%s word %d is not HALT", path, index)
			break
		}
	}
}

@(test)
fixtures_encode_like_c :: proc(t: ^testing.T) {
	dispatch := DISPATCH_WORDS
	memory := MEMORY_WORDS
	expect_words(t, "examples/dispatch.uasm", dispatch[:])
	expect_words(t, "examples/memory.uasm", memory[:])
	program, _ := assemble(assemble_file_text("examples/dispatch.uasm"))
	testing.expect_value(t, program.dispatch[0x20], 2)
	testing.expect_value(t, program.dispatch[0x21], 3)
	testing.expect_value(t, program.dispatch[0], microcode.DISPATCH_UNSET)
	testing.expect_value(t, program.dispatch[1023], microcode.DISPATCH_UNSET)
}

@(test)
format_round_trips :: proc(t: ^testing.T) {
	words: [dynamic]u64
	defer delete(words)
	dispatch := DISPATCH_WORDS
	memory := MEMORY_WORDS
	append(&words, ..dispatch[:])
	append(&words, ..memory[:])
	buffer: [microcode.FORMAT_BUFFER_SIZE]byte
	for word in words {
		text := microcode.format(word, buffer[:])
		program, diagnostic := assemble(text)
		testing.expectf(t, diagnostic.message == "", "%q: %s", text, diagnostic.message)
		testing.expectf(t, program.control[0] == word, "%q: got %016X want %016X", text, program.control[0], word)
	}
}

@(test)
canonical_text :: proc(t: ^testing.T) {
	buffer: [microcode.FORMAT_BUFFER_SIZE]byte
	dispatch := DISPATCH_WORDS
	expected := [8]string {
		"PASS_M A0 ONE -> M0",
		"DISPATCH M0 0 1 0x20",
		"HALT",
		"CALL 0x007",
		"SUB A2 ONE FLAGS",
		"IF NZ JMP 0x002",
		"HALT",
		"ADD A2 ONE -> A2 RET",
	}
	for word, index in dispatch {
		testing.expect_value(t, microcode.format(word, buffer[:]), expected[index])
	}
	source := "EXTRACT TOS ZERO 8 4 -> NPC FLAGS POP LOADB\nTRAP 8\nPASS_L A0 ZERO\nIF C DISPATCH TOS 3 10 0x3FF\n" +
		"PASS_M A0 IE -> IE NATIVE"
	program, diagnostic := assemble(source)
	testing.expect_value(t, diagnostic.message, "")
	// Hand-encoded: SEQ NATIVE 4, ALU PASS_M 1, M IE 27, DEST_KIND M space 2, DEST IE 26.
	testing.expect_value(t, program.control[4], 0x400002006E1A0000)
	lines := strings.split_lines(source, context.temp_allocator)
	for line, index in lines {
		testing.expect_value(t, microcode.format(program.control[index], buffer[:]), line)
	}
}

@(test)
fault_vector_names :: proc(t: ^testing.T) {
	buffer: [microcode.FORMAT_BUFFER_SIZE]byte
	source := "PASS_M A0 FAULT_ADDRESS -> FAULT_VECTOR\nPASS_M A0 IR_ADDRESS -> A1\nPASS_M A0 ONE -> MRET_CLEAR"
	program, diagnostic := assemble(source)
	testing.expect_value(t, diagnostic.message, "")
	// Hand-encoded (ABI v7): ALU PASS_M 1, M FAULT_ADDRESS 28 or IR_ADDRESS 29, then DEST_KIND M
	// space 2 with DEST FAULT_VECTOR 27, or DEST_KIND A 1 with DEST 1. Then M ONE 17 with M-space
	// DEST MRET_CLEAR 28.
	testing.expect_value(t, program.control[0], 0x00000200721B0000)
	testing.expect_value(t, program.control[1], 0x0000020075010000)
	testing.expect_value(t, program.control[2], 0x00000200461C0000)
	lines := strings.split_lines(source, context.temp_allocator)
	for line, index in lines {
		testing.expect_value(t, microcode.format(program.control[index], buffer[:]), line)
	}
}

@(test)
rejections :: proc(t: ^testing.T) {
	too_many := strings.repeat("HALT\n", 4097, context.temp_allocator)
	cases := [?][2]string {
		{"JMP dangling", "undefined label"},
		{"ADD A256 ONE", "Invalid A register"},
		{"EXTRACT A0 M0 31 2", "Invalid bit field"},
		{"DISPATCH M0 0 11 0", "Invalid dispatch"},
		{"ADD A0 ONE ADD A0 ONE", "Duplicate clause"},
		{"HALT HALT", "Duplicate clause"},
		{"ADD A0 M0 DISPATCH M1 0 1 0", "Conflicting M source"},
		{"HALT\nHALT\n.org 1", ".org"},
		{".org 4096\nHALT", ".org"},
		{too_many, "exceeds 4096"},
		{"HALT\n.dispatch 1024 0", "Invalid dispatch table index"},
		{"a: HALT\na: HALT", "Duplicate label"},
		{"HALT\n.dispatch 1 0\n.dispatch 1 0", "Duplicate dispatch"},
		{"IF Z HALT", "IF requires"},
		{"ADD A0 ONE HALT", "HALT cannot combine"},
		{"IF Z RET\nPASS_M A0 M0 STORE TRAP 1", "bus transaction"},
		{"PASS_L A0 M0 LOAD -> A1 TRAP 1", "bus transaction"},
		{"PASS_L A0 NEXT_WORD LOAD", "bus transaction"},
		{"PASS_L A0 RPOP STORE", "Conflicting bus users"},
		{"PASS_L A0 ZERO -> DSP PUSH", "DSP or DS_BASE"},
		{"EXTRACT A0 ZERO 0 4 DISPATCH ZERO 0 1 0", "DISPATCH cannot combine"},
		{"DISPATCH ZERO 0 1 1024", "Invalid dispatch"},
		{"TRAP 256", "Invalid TRAP"},
		{"JMP 4096", "Invalid microaddress"},
		{"JMP end\nend:", "undefined label"},
		{"FROB", "Unknown clause"},
		{"ADD A0", "Missing datapath"},
		{"", "Expected at least one"},
	}
	for entry in cases {
		_, diagnostic := assemble(entry[0])
		testing.expectf(t, strings.contains(diagnostic.message, entry[1]),
		                "%q: got %q, want %q", entry[0], diagnostic.message, entry[1])
	}
}

@(test)
bom_and_blank_lines :: proc(t: ^testing.T) {
	blank, blank_diagnostic := assemble("\xEF\xBB\xBF\n\t \n; comment\nHALT\n")
	labeled, labeled_diagnostic := assemble("\xEF\xBB\xBFstart: HALT\n")
	testing.expect_value(t, blank_diagnostic.message, "")
	testing.expect_value(t, labeled_diagnostic.message, "")
	testing.expect(t, blank == labeled)
	testing.expect_value(t, blank.control[0], microcode.HALT_WORD)
}

@(test)
org_and_labels :: proc(t: ^testing.T) {
	program, diagnostic := assemble("start: JMP far\n.org 0x10\nfar: IF NZ CALL start\nPUSH\n.dispatch 0 far")
	testing.expect_value(t, diagnostic.message, "")
	testing.expect_value(t, program.control[1], microcode.HALT_WORD)
	testing.expect_value(t, program.dispatch[0], 16)
	jump, _ := microcode.decode(program.control[0])
	testing.expect_value(t, jump.target, 16)
	call, _ := microcode.decode(program.control[16])
	testing.expect_value(t, call.seq, microcode.Seq.CALL)
	testing.expect_value(t, call.cond, microcode.Cond.NZ)
	testing.expect_value(t, call.target, 0)
}

@(test)
image_round_trip :: proc(t: ^testing.T) {
	program, _ := assemble(assemble_file_text("examples/dispatch.uasm"))
	data := microcode.image_bytes(&program)
	testing.expect_value(t, len(data), 34824)
	testing.expect_value(t, string(data[:8]), "C32U\x03\x00\x00\x00")
	loaded, ok := microcode.read_image(data[:])
	testing.expect(t, ok)
	testing.expect(t, loaded == program)

	bad := data
	bad[4] = 2
	_, ok = microcode.read_image(bad[:])
	testing.expect(t, !ok)
	bad = data
	bad[8 + 7] = 0xF0
	_, ok = microcode.read_image(bad[:])
	testing.expect(t, !ok)
	bad = data
	bad[8 + 8 * 4096 + 1] = 0x11
	_, ok = microcode.read_image(bad[:])
	testing.expect(t, !ok)
	_, ok = microcode.read_image(data[:len(data) - 1])
	testing.expect(t, !ok)
}

@(test)
decode_matches_validity_rules :: proc(t: ^testing.T) {
	halt := microcode.HALT_WORD
	invalid := [?]u64 {
		u64(8) << 60,
		u64(7) << 60 | u64(256) << 45,
		u64(1) << 57,
		halt | u64(1) << 57,
		halt | u64(1) << 10,
		u64(3) << 60 | u64(1) << 45,
		u64(4) << 60 | u64(1) << 45,
		u64(7) << 57 | u64(1) << 60,
		u64(14) << 41,
		u64(3) << 39 | u64(63) << 31, // DEEP beyond the near reach (ADR 0033)
		u64(30) << 26,
		u64(3) << 24,
		u64(1) << 16,
		u64(2) << 24 | u64(29) << 16,
		u64(5) << 11,
		u64(1) << 5,
		u64(12) << 41 | u64(31) << 5 | 1,
		u64(5) << 60 | 10,
		u64(5) << 60 | u64(1) << 11,
		u64(5) << 60 | u64(12) << 41,
		u64(5) << 60 | u64(1024) << 45,
		u64(1) << 11 | u64(26) << 26,
		u64(1) << 11 | u64(2) << 24 | u64(21) << 16,
		u64(2) << 11 | u64(7) << 60,
		u64(26) << 26 | u64(5) << 60,
		u64(1) << 11 | u64(21) << 26,
		u64(2) << 24 | u64(19) << 16 | u64(1) << 14,
		u64(2) << 24 | u64(23) << 16 | u64(2) << 14,
	}
	for word in invalid {
		_, ok := microcode.decode(word)
		testing.expectf(t, !ok, "%016X decoded", word)
	}
	valid := [?]u64 {
		0,
		halt,
		u64(26) << 26,
		u64(27) << 26,
		u64(2) << 24 | u64(21) << 16,
		u64(2) << 24 | u64(26) << 16,
		u64(28) << 26,
		u64(29) << 26,
		u64(2) << 24 | u64(27) << 16,
		u64(2) << 24 | u64(28) << 16,
		u64(1) << 11 | u64(2) << 24 | u64(19) << 16,
		u64(5) << 60 | 9 | u64(1023) << 45,
		u64(12) << 41 | u64(24) << 5 | 7,
		u64(3) << 39,
	}
	for word in valid {
		micro, ok := microcode.decode(word)
		testing.expectf(t, ok, "%016X rejected", word)
		testing.expect_value(t, microcode.encode(micro), word)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
