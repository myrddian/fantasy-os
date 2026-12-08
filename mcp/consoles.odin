/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import "core:strings"
import "core:unicode/utf8"
import "cons32:simulator/machine"

// The console tools (ADR 0028 §5): console_list, console_cells and console_send read the kernel's
// console record (spec/abi/kernel-v6.md#the-console-record) through info-block word 18, and
// console_send writes its request slot. frame_read is in frame.odin.

CONSOLE_TOOL_COUNT :: 3
SEND_DEFAULT_CLOCKS :: 2_000_000
SEND_STEP_CLOCKS :: 20_000
MAX_SEND_EVENTS :: 1024
@(private = "file")
CHARACTER_EVENT :: u32(7) << 24

console_tools :: proc() -> [CONSOLE_TOOL_COUNT]Tool {
	one := object_schema("id")
	one.properties["id"] = {type = "integer", minimum = 1, maximum = machine.CONSOLE_ENTRIES}
	send := object_schema("id")
	send.properties["id"] = {type = "integer", minimum = 1, maximum = machine.CONSOLE_ENTRIES}
	send.properties["text"] = {type = "string"}
	send.properties["events"] = {
		type = "array",
		items = Item{"integer", 0, 0xffffffff},
		min_items = 1,
		max_items = MAX_SEND_EVENTS,
	}
	send.properties["clocks"] = {type = "integer", minimum = 1, maximum = machine.MAX_RUN_CLOCKS}
	return {
		{"console_list", "The kernel's console table: id, kind, owner, size, cursor, changes, shown and " +
			"a pixel console's surface size.", object_schema()},
		{"console_cells", "Read one text console's grid as UTF-8 lines, ring unwrapped, trailing blanks trimmed.", one},
		{"console_send", "Push text or event words into one console through the kernel's request slot, " +
			"running clocks (default 2,000,000 per 16 events) until it takes them. Reply gives pushed.", send},
	}
}

call_console_tool :: proc(system: ^machine.Machine, call: Reply, name: string, arguments: json.Object) -> (bool, bool) {
	switch name {
	case "console_list":
		if len(arguments) != 0 {
			return tool_error(call, "This tool accepts no arguments"), true
		}
		return console_list(system, call), true
	case "console_cells":
		return console_cells(system, call, arguments), true
	case "console_send":
		return console_send(system, call, arguments), true
	case "frame_read":
		return frame_read(system, call, arguments), true
	}
	return false, false
}

console_error_message :: proc(error: machine.Console_Error, kernel: machine.Kernel_Error) -> string {
	switch error {
	case .Kernel:
		return kernel_error_message(kernel)
	case .No_Record:
		return "The kernel has no console record: info-block word 18 is 0 (a kernel before kernel-v6)"
	case .Bad_Record:
		return "The console record has a header or entry field out of range, or leaves RAM"
	case .Updating:
		return "The machine stopped while the kernel wrote a console entry: run a few clocks and retry"
	case .None:
	}
	return ""
}

@(rodata)
CONSOLE_KINDS := [?]string{"free", "text", "pixel"}

Console_Summary :: struct {
	id:                 u32,
	kind:               string,
	owner:              i32,
	w, h:               u32,
	cursor_x, cursor_y: u32,
	changes:            u32,
	shown:              bool,
	surface_w:          u32, // a pixel console's surface in pixels, 0 for a text console
	surface_h:          u32,
}

// The consoles that exist, in id order. 64 of these fit under the reply cap.
console_list :: proc(system: ^machine.Machine, call: Reply) -> bool {
	record, error, kernel := machine.read_console_record(system)
	if error != .None {
		return tool_error(call, console_error_message(error, kernel))
	}
	consoles := make([dynamic]Console_Summary, 0, machine.CONSOLE_ENTRIES)
	defer delete(consoles)
	for e in record.entries {
		if e.kind != machine.CONSOLE_KIND_FREE {
			append(&consoles, Console_Summary{
				e.id, CONSOLE_KINDS[e.kind], e.owner, e.width, e.height, e.cursor_x, e.cursor_y, e.changes, e.shown,
				e.surface_w, e.surface_h,
			})
		}
	}
	return large_result(call, struct { consoles: []Console_Summary }{consoles[:]})
}

// The console named by arguments' id, which must be a text console unless any_kind is set, or a
// message saying why there is none. extra counts the arguments beside id.
named_console :: proc(
	system: ^machine.Machine,
	arguments: json.Object,
	extra: int,
	any_kind := false,
) -> (
	machine.Console_Record,
	machine.Console_Entry,
	string,
) {
	id, valid := unsigned_argument(arguments["id"], 1, machine.CONSOLE_ENTRIES)
	if !valid || len(arguments) != 1 + extra {
		return {}, {}, "id must be a console id from 1 to 64"
	}
	record, error, kernel := machine.read_console_record(system)
	if error != .None {
		return {}, {}, console_error_message(error, kernel)
	}
	entry := record.entries[id - 1]
	if entry.kind == machine.CONSOLE_KIND_FREE {
		return {}, {}, fmt.tprintf("Console %d is free: no console has that id", id)
	}
	if entry.kind != machine.CONSOLE_KIND_TEXT && !any_kind {
		return {}, {}, fmt.tprintf("Console %d is %s, not a text console", id, CONSOLE_KINDS[entry.kind])
	}
	return record, entry, ""
}

// {w, h, lines}: the grid in console-row order. The reply is written by hand, as console_read's
// is. A full 128 x 64 grid fits the 64 KiB reply cap.
console_cells :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	_, entry, message := named_console(system, arguments, 0)
	if message != "" {
		return tool_error(call, message)
	}
	lines := machine.console_lines(system, entry)
	defer {
		for line in lines {
			delete(line)
		}
		delete(lines)
	}
	result: strings.Builder
	defer strings.builder_destroy(&result)
	fmt.sbprintf(&result, `{{"w":%d,"h":%d,"lines":[`, entry.width, entry.height)
	for line, index in lines {
		write_json_string(&result, line)
		strings.write_byte(&result, ',' if index + 1 < len(lines) else ']')
	}
	strings.write_byte(&result, '}')
	return structured_reply(call, strings.to_string(result))
}

// The events of a console_send: text as one character event per code point, or the words given.
send_events :: proc(arguments: json.Object) -> (events: [dynamic]u32, extra: int, message: string) {
	text, has_text := arguments["text"].(json.String)
	list, has_events := arguments["events"].(json.Array)
	if has_text == has_events {
		return nil, 0, "Give either text or events"
	}
	if has_text {
		if text == "" || utf8.rune_count_in_string(text) > MAX_SEND_EVENTS {
			return nil, 0, fmt.tprintf("text must hold 1 to %d characters", MAX_SEND_EVENTS)
		}
		for character in text {
			append(&events, CHARACTER_EVENT | u32(character))
		}
		return events, 1, ""
	}
	if len(list) < 1 || len(list) > MAX_SEND_EVENTS {
		return nil, 0, fmt.tprintf("events must hold 1 to %d words", MAX_SEND_EVENTS)
	}
	for value in list {
		word, valid := unsigned_argument(value, 0, 0xffffffff)
		if !valid {
			delete(events)
			return nil, 0, "Each event must be a 32-bit unsigned integer"
		}
		append(&events, word)
	}
	return events, 1, ""
}

// {pushed}: the events the kernel took, in order, 16 to a request. A request the console refuses
// part of, as with a full queue, no foreground task or a type ConPush refuses, ends the call.
console_send :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	clocks := u32(SEND_DEFAULT_CLOCKS)
	extra := 0
	if value, present := arguments["clocks"]; present {
		valid: bool
		clocks, valid = unsigned_argument(value, 1, machine.MAX_RUN_CLOCKS)
		if !valid {
			return tool_error(call, fmt.tprintf("clocks must be an integer from 1 to %d", machine.MAX_RUN_CLOCKS))
		}
		extra = 1
	}
	events, given, message := send_events(arguments)
	defer delete(events)
	if message != "" {
		return tool_error(call, message)
	}
	record, entry, problem := named_console(system, arguments, given + extra, true)
	if problem != "" {
		return tool_error(call, problem)
	}
	if sequence, done, _ := machine.console_request_state(system, record); sequence != done {
		return tool_error(call, "An earlier request still waits for the kernel: run clocks and retry")
	}
	pushed := 0
	for start := 0; start < len(events); start += machine.CONSOLE_EVENTS {
		chunk := events[start:min(start + machine.CONSOLE_EVENTS, len(events))]
		taken, failure := send_chunk(system, record, entry, chunk, clocks)
		if failure != "" {
			return tool_error(call, fmt.tprintf("%s; the requests before it pushed %d events", failure, pushed))
		}
		pushed += taken
		if taken < len(chunk) {
			break
		}
	}
	return tool_result(call, struct { pushed: int }{pushed})
}

// Writes one request and runs clocks in steps until the kernel's ticks have taken it, at most
// clocks. The kernel takes 4 events a tick, so a request that runs out of clocks, or that a halt,
// fault or breakpoint cuts short, may be partly pushed: it stays pending in the slot, the kernel
// finishes it when the machine next runs, and taken is 0 because the slot gives no count until
// then.
send_chunk :: proc(
	system: ^machine.Machine,
	record: machine.Console_Record,
	entry: machine.Console_Entry,
	chunk: []u32,
	clocks: u32,
) -> (
	taken: int,
	failure: string,
) {
	sequence := machine.console_request(system, record, entry, chunk)
	ran := u32(0)
	for {
		_, done, count := machine.console_request_state(system, record)
		if done == sequence {
			if i32(count) < 0 {
				return 0, fmt.tprintf("The kernel found no console %d, or a new one in its place", entry.id)
			}
			return int(count), ""
		}
		if ran >= clocks {
			return 0, fmt.tprintf("The kernel did not finish the request within %d clocks: it stays pending, " +
				"and the kernel pushes the rest of its events as the machine runs", clocks)
		}
		result, reason := machine.run_until(system, min(SEND_STEP_CLOCKS, clocks - ran))
		ran += u32(result.clocks)
		if reason != .Budget {
			return 0, "The machine halted, faulted or hit a breakpoint before the kernel finished the request"
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
