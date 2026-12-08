/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:fmt"
import "core:testing"

// Copies within one buffer, checked against Odin's copy, which has memmove semantics.
@(private = "file")
COPY_BYTES :: 8192

@(private = "file")
Copy_Case :: struct {
	dst, source, count, opcode: u32,
}

// Runs one block on a patterned buffer and expects the memmove result and a zero result.
@(private = "file")
expect_memmove :: proc(t: ^testing.T, moving: Copy_Case, loc := #caller_location) {
	system: Machine
	if !testing.expect(t, init(&system), loc = loc) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	dst, source := BLOCK_BUFFER + moving.dst, BLOCK_BUFFER + moving.source
	emit_block(&b, dst, source, moving.count, moving.opcode)
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image), loc = loc) {
		return
	}

	initial := make([]u8, COPY_BYTES)
	defer delete(initial)
	for &value, index in initial {
		value = u8(31 * index + index / 251 + 7)
	}
	expected := make([]u8, COPY_BYTES)
	defer delete(expected)
	copy(expected, initial)
	width := (moving.count & 0x7fffffff) * (4 if moving.opcode == 0x3e else 1)
	copy(expected[moving.dst:moving.dst + width], initial[moving.source:moving.source + width])
	mem := system.ram[BLOCK_BUFFER:BLOCK_BUFFER + COPY_BYTES]
	copy(mem, initial)

	result, reason := run_until(&system, 200_000)
	label := fmt.tprintf("opcode %02X dst +%d src +%d count %08X", moving.opcode, moving.dst,
	                     moving.source, moving.count)
	testing.expectf(t, reason == .Halted, "%s: stopped with %v", label, reason, loc = loc)
	testing.expectf(t, result.state.native.tos == 0, "%s: result %08X", label,
	                result.state.native.tos, loc = loc)
	testing.expectf(t, bytes.equal(mem, expected), "%s: memory differs from memmove", label, loc = loc)
}

@(test)
movew_overlap_matches_memmove :: proc(t: ^testing.T) {
	for count in ([?]u32{1, 31, 32, 33, 1000}) {
		// Forward across an overlap, backward across one, and explicit backward.
		expect_memmove(t, {16, 20, count, 0x3e})
		expect_memmove(t, {20, 16, count, 0x3e})
		expect_memmove(t, {16, 400, count, 0x3e})
		expect_memmove(t, {400, 16, count, 0x3e})
		expect_memmove(t, {28, 16, count | 0x80000000, 0x3e})
		expect_memmove(t, {4000, 16, count, 0x3e})
	}
}

@(test)
moveb_every_offset_matches_memmove :: proc(t: ^testing.T) {
	for dst_offset in u32(0)..<4 {
		for source_offset in u32(0)..<4 {
			for count in ([?]u32{1, 33, 73}) {
				expect_memmove(t, {64 + dst_offset, 40 + source_offset, count, 0x3f})
				expect_memmove(t, {40 + dst_offset, 64 + source_offset, count, 0x3f})
				expect_memmove(t, {600 + dst_offset, 40 + source_offset, count, 0x3f})
				expect_memmove(t, {64 + dst_offset, 40 + source_offset, count | 0x80000000, 0x3f})
			}
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
