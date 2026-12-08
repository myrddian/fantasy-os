/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:hash"
import "core:testing"

// RAM access of the debugger (debug.odin): round trips and rejections that change nothing.

@(private)
ram_hash :: proc(system: ^Machine) -> u32 {
	return hash.crc32(system.ram)
}

@(test)
memory_round_trip :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	testing.expect_value(t, write_memory(&system, 0x1000, {0xDEADBEEF, 0x01020304}, 4), Debug_Error.None)
	words, error := read_memory(&system, 0x1000, 2, 4)
	defer delete(words)
	testing.expect_value(t, error, Debug_Error.None)
	testing.expect(t, len(words) == 2 && words[0] == 0xDEADBEEF && words[1] == 0x01020304)

	// The word is little-endian, so its bytes read back from the lowest address up.
	bytes, byte_error := read_memory(&system, 0x1000, 5, 1)
	defer delete(bytes)
	testing.expect_value(t, byte_error, Debug_Error.None)
	testing.expect(t, len(bytes) == 5 && bytes[0] == 0xEF && bytes[3] == 0xDE && bytes[4] == 0x04)

	// A byte write keeps only the low 8 bits and an odd address is fine for bytes.
	testing.expect_value(t, write_memory(&system, 0x2001, {0x1AB, 0x7F}, 1), Debug_Error.None)
	check, _ := read_memory(&system, 0x2000, 4, 1)
	defer delete(check)
	testing.expect(t, len(check) == 4 && check[0] == 0 && check[1] == 0xAB && check[2] == 0x7F)

	// The last word and the last byte of RAM are in range.
	testing.expect_value(t, write_memory(&system, 0x00FFFFFC, {1}, 4), Debug_Error.None)
	testing.expect_value(t, write_memory(&system, 0x00FFFFFF, {2}, 1), Debug_Error.None)
}

@(test)
memory_rejections_change_nothing :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	before := ram_hash(&system)

	Case :: struct {
		address: u32,
		count, width: int,
		error: Debug_Error,
	}
	cases := [?]Case{
		{0xF0000000, 1, 4, .Out_Of_Range},
		{0x01000000, 1, 1, .Out_Of_Range},
		{0x00FFFFFC, 2, 4, .Out_Of_Range},
		{0x00FFFFFF, 2, 1, .Out_Of_Range},
		{0x1002, 1, 4, .Misaligned},
		{0x1000, 257, 1, .Bad_Count},
		{0x1000, 0, 4, .Bad_Count},
		{0x1000, 1, 2, .Bad_Width},
	}
	values: [257]u32
	for item in cases {
		words, read_error := read_memory(&system, item.address, item.count, item.width)
		testing.expect_value(t, read_error, item.error)
		testing.expect(t, words == nil)
		count := min(item.count, len(values))
		testing.expect_value(t, write_memory(&system, item.address, values[:count], item.width), item.error)
	}
	// A write of 257 values is rejected by length alone.
	testing.expect_value(t, write_memory(&system, 0x1000, values[:], 1), Debug_Error.Bad_Count)
	testing.expect_value(t, ram_hash(&system), before)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
