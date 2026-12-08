/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:strings"

// The kernel's console record (spec/abi/kernel-v6.md#the-console-record, ADR 0028 §5), found
// through info-block word 18. It is read and its request slot written through RAM only, while
// the machine is stopped, so it needs no change to the snapshot or the C ABI. An entry gives the
// addresses of its console's top, cursor and change counter in the kernel's console object, and
// those are read from there: the machine is stopped, so the read cannot tear (ruling G1-R5).

CONSOLE_RECORD_VERSION :: 1
CONSOLE_ENTRIES :: 64
CONSOLE_EVENTS :: 16
CONSOLE_KIND_FREE :: 0
CONSOLE_KIND_TEXT :: 1
CONSOLE_KIND_PIXEL :: 2
@(private = "file")
HEADER_WORDS :: 3
@(private = "file")
ENTRY_WORDS :: 14
@(private = "file")
REQUEST_WORDS :: 5 + CONSOLE_EVENTS
@(private = "file")
RECORD_WORDS :: HEADER_WORDS + CONSOLE_ENTRIES * ENTRY_WORDS + REQUEST_WORDS
@(private = "file")
MAX_COLUMNS :: 128
@(private = "file")
MAX_ROWS :: 64

Console_Error :: enum {
	None,
	Kernel, // no valid info block: the kernel error says why
	No_Record, // word 18 is 0, a kernel before kernel-v6
	Bad_Record, // a header or entry field out of range, or a record or grid that leaves RAM
	Updating, // an entry's sequence is odd: the machine stopped while the kernel wrote it
}

// One console. owner is -1 for none. top, cursor_x, cursor_y and changes are read through the
// entry's live and changes addresses, and are 0 for a console that is not text.
Console_Entry :: struct {
	id, kind:                   u32,
	owner:                      i32,
	width, height, grid:        u32,
	live_address, changes_address: u32,
	shown:                      bool,
	surface, surface_bytes:     u32,
	surface_w, surface_h:       u32, // a pixel console's surface in pixels, 0 for text
	serial, sequence:           u32,
	top, cursor_x, cursor_y:    u32,
	changes:                    u32,
}

Console_Record :: struct {
	address: u32,
	entries: [CONSOLE_ENTRIES]Console_Entry,
}

// The record, every entry checked. kernel holds the info block's error for .Kernel.
read_console_record :: proc(machine: ^Machine) -> (record: Console_Record, error: Console_Error, kernel: Kernel_Error) {
	info: Kernel_Info
	info, kernel = read_kernel_info(machine)
	if kernel != .None {
		return {}, .Kernel, kernel
	}
	if info.console_record == 0 {
		return {}, .No_Record, .None
	}
	if !fits(machine, info.console_record, RECORD_WORDS) {
		return {}, .Bad_Record, .None
	}
	words, _ := read_words(machine, info.console_record, HEADER_WORDS + CONSOLE_ENTRIES * ENTRY_WORDS)
	defer delete(words)
	if words[0] != CONSOLE_RECORD_VERSION || words[1] != CONSOLE_ENTRIES || words[2] != 4 * ENTRY_WORDS {
		return {}, .Bad_Record, .None
	}
	record.address = info.console_record
	for index in 0 ..< CONSOLE_ENTRIES {
		entry := entry_of(words[HEADER_WORDS + index * ENTRY_WORDS:][:ENTRY_WORDS], u32(index + 1))
		if entry.sequence % 2 != 0 {
			return {}, .Updating, .None
		}
		if !read_live(machine, &entry) || !entry_valid(machine, entry) {
			return {}, .Bad_Record, .None
		}
		record.entries[index] = entry
	}
	return record, .None, .None
}

@(private = "file")
entry_of :: proc(w: []u32, id: u32) -> Console_Entry {
	return {
		id, w[0], i32(w[1]), w[2], w[3], w[4], w[5], w[6], w[7] != 0, w[8], w[9], w[10], w[11], w[12], w[13],
		0, 0, 0, 0,
	}
}

// Reads a text entry's top, cursor and change counter from the console object. False when the
// addresses leave RAM.
@(private = "file")
read_live :: proc(machine: ^Machine, e: ^Console_Entry) -> bool {
	if e.kind != CONSOLE_KIND_TEXT {
		return true
	}
	if !fits(machine, e.live_address, 3) || !fits(machine, e.changes_address, 1) {
		return false
	}
	live, _ := read_words(machine, e.live_address, 3)
	defer delete(live)
	changes, _ := read_words(machine, e.changes_address, 1)
	defer delete(changes)
	e.top, e.cursor_x, e.cursor_y, e.changes = live[0], live[1], live[2], changes[0]
	return true
}

@(private = "file")
entry_valid :: proc(machine: ^Machine, e: Console_Entry) -> bool {
	switch e.kind {
	case CONSOLE_KIND_FREE:
		return true
	case CONSOLE_KIND_PIXEL:
		return u64(e.surface_bytes) == u64(e.surface_w) * u64(e.surface_h) &&
			u64(e.surface) + u64(e.surface_bytes) <= u64(machine.ram_bytes)
	case CONSOLE_KIND_TEXT:
		return e.width >= 1 && e.width <= MAX_COLUMNS && e.height >= 1 && e.height <= MAX_ROWS &&
			e.top < e.height &&
			u64(e.grid) + 2 * u64(e.width * e.height) <= u64(machine.ram_bytes)
	}
	return false
}

// The console's rows in console order, from the ring's top, as UTF-8 through CP437 with trailing
// blank cells (space or NUL) trimmed, as console_read gives text RAM. The caller owns the lines
// and each string, allocated with the context allocator. e is a checked text entry.
console_lines :: proc(machine: ^Machine, e: Console_Entry) -> []string {
	lines := make([]string, e.height)
	for y in 0 ..< e.height {
		row := e.grid + 2 * e.width * ((y + e.top) % e.height)
		cells := machine.ram[row:][:2 * e.width]
		last := -1
		for x in 0 ..< int(e.width) {
			if cells[2 * x] != ' ' && cells[2 * x] != 0 {
				last = x
			}
		}
		builder: strings.Builder
		for x in 0 ..= last {
			strings.write_rune(&builder, cp437_rune(cells[2 * x]))
		}
		lines[y] = strings.to_string(builder)
	}
	return lines
}

// The request slot's sequence, done and count words.
console_request_state :: proc(machine: ^Machine, record: Console_Record) -> (sequence, done, count: u32) {
	words, _ := read_words(machine, request_address(record), 4)
	defer delete(words)
	return words[0], words[1], words[3]
}

// Writes a request for up to 16 events on the console of entry e, its id and serial, the sequence
// last, and returns that sequence. The caller checked that no request waits and that the machine
// is stopped.
console_request :: proc(machine: ^Machine, record: Console_Record, e: Console_Entry, events: []u32) -> u32 {
	assert(len(events) >= 1 && len(events) <= CONSOLE_EVENTS)
	address := request_address(record)
	_, done, _ := console_request_state(machine, record)
	head := [3]u32{e.id, u32(len(events)), e.serial}
	write_memory(machine, address + 8, head[:], 4)
	write_memory(machine, address + 20, events, 4)
	sequence := [1]u32{done + 1}
	write_memory(machine, address, sequence[:], 4)
	return sequence[0]
}

@(private = "file")
request_address :: proc(record: Console_Record) -> u32 {
	return record.address + 4 * (HEADER_WORDS + CONSOLE_ENTRIES * ENTRY_WORDS)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
