/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"

// The console record (console_record.odin, spec/abi/kernel-v6.md#the-console-record) built by
// hand in RAM behind an info block: an entry's live fields are read through its addresses, and an
// entry the kernel is writing, its sequence odd, makes the whole record refused.

@(private = "file")
RECORD :: 0x00D10000
@(private = "file")
CONSOLE :: 0x00D20000 // a console object: top, cursor x and cursor y, then the change counter
@(private = "file")
GRID :: 0x00D30000

@(private = "file")
put_record :: proc(t: ^testing.T, system: ^Machine, sequence: u32) {
	put(t, system, KERNEL_INFO_ADDRESS, KERNEL_MAGIC, 2, 0x00D00000, 0x00D01000, 64, 0x00D02000, 0, 1024, 0, 0,
		0x00004000, 0x00C00000, 0x01000000, 0x00002000, 0, 0, 0, 0, RECORD)
	put(t, system, RECORD, 1, 64, 56)
	// Console 2: 4 x 2 at GRID, owned by task 3, its ring top 1, cursor (2, 1), 9 changes.
	put(t, system, RECORD + 12 + 56, 1, 3, 4, 2, GRID, CONSOLE, CONSOLE + 12, 0, 0, 0, 0, 0, 7, sequence)
	put(t, system, CONSOLE, 1, 2, 1, 9)
	put(t, system, GRID, 0x07420741, 0, 0x07440743, 0) // row 0 "AB", row 1 "CD"
}

@(test)
console_record_reads_live_fields_and_unwraps_the_ring :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_record(t, &system, 4)
	record, error, _ := read_console_record(&system)
	if !testing.expect_value(t, error, Console_Error.None) {
		return
	}
	e := record.entries[1]
	testing.expect_value(t, e.top, 1)
	testing.expect_value(t, e.cursor_x, 2)
	testing.expect_value(t, e.cursor_y, 1)
	testing.expect_value(t, e.changes, 9)
	testing.expect_value(t, e.serial, 7)
	lines := console_lines(&system, e)
	defer {
		for line in lines {
			delete(line)
		}
		delete(lines)
	}
	testing.expect_value(t, len(lines), 2)
	testing.expect_value(t, lines[0], "CD")
	testing.expect_value(t, lines[1], "AB")
}

@(test)
console_record_refuses_an_entry_being_written :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_record(t, &system, 5)
	_, error, _ := read_console_record(&system)
	testing.expect_value(t, error, Console_Error.Updating)
}

// A record lives in guest RAM, so any word of it may be wrong: an entry whose kind, size, ring
// top, grid or live addresses are out of range, misaligned or outside RAM is refused before
// anything is read through it.
@(test)
console_record_refuses_an_entry_out_of_range :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	entry :: RECORD + 12 + 56
	end := u32(system.ram_bytes)
	cases := [?][2]u32 {
		{entry, 3}, // no such kind
		{entry + 8, 129}, // wider than a console can be
		{entry + 12, 0}, // no rows
		{entry + 16, end - 12}, // a grid of 16 bytes that ends past RAM
		{entry + 20, end - 8}, // live words that end past RAM
		{entry + 20, CONSOLE + 2}, // live words off a word boundary
		{entry + 24, end}, // a change counter outside RAM
		{CONSOLE, 2}, // a ring top that is not a row
	}
	for c in cases {
		put_record(t, &system, 4)
		put(t, &system, c[0], c[1])
		_, error, _ := read_console_record(&system)
		testing.expectf(t, error == .Bad_Record, "word %08x = %08x gave %v", c[0], c[1], error)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
