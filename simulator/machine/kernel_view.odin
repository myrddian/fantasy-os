/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:fmt"
import "core:strings"

// The records a CONS-32 kernel keeps for debuggers (spec/abi/kernel-v2.md, ADR 0011 "Debugging
// through MCP"): the crash record, the task table and the symbol table, found through the info
// block (kernel_info.odin). They are read through read_memory, so only RAM is touched, and nothing
// is read but these records.

@(private = "file")
TASK_STATES :: 6 // free to held (spec/abi/kernel-v6.md#the-held-state)
@(private = "file")
TASK_PRIORITIES :: 3

// The crash record, its trap frame words named as in Trap_Frame. A sequence of 0 means no crash.
Crash_Record :: struct {
	sequence, task:                       u32,
	name:                                 string,
	reason, pc, npc, dsp, rsp, fp:        u32,
	ds_limit, ds_base, rs_limit, rs_base: u32,
	ie, fault_address:                    u32,
	backtrace:                            []u32,
	version, refusal_cause:               u32,
}

Task_Entry :: struct {
	id, state, priority: u32,
	name:                string,
	heap_pages, entry:   u32,
	exit_code:           i32,
	parent:              u32,
}

Kernel_Symbol :: struct {
	name:         string,
	shim, target: u32,
}

// Everything read_kernel_view decodes: all 64 task entries, free ones included, the symbol
// entries in use and, when the machine has a kernel object that matches the running kernel, its
// symbols placed from __kernel_start to kernel_end (place_kernel_object). Strings and slices are
// allocated with context.allocator and destroy_kernel_view frees them, except the placed
// symbols' names, which are the machine's.
Kernel_View :: struct {
	info:       Kernel_Info,
	crash:      Crash_Record,
	tasks:      []Task_Entry,
	symbols:    []Kernel_Symbol,
	kernel:     []Placed_Symbol,
	kernel_end: u32,
}

// Decodes the info block and the three records. On an error it returns an empty view.
read_kernel_view :: proc(machine: ^Machine) -> (Kernel_View, Kernel_Error) {
	view: Kernel_View
	error: Kernel_Error
	view.info, error = read_kernel_info(machine)
	if error == .None {
		view.crash, error = read_crash_record(machine, view.info)
	}
	if error == .None {
		view.tasks, error = read_tasks(machine, view.info)
	}
	if error == .None {
		view.symbols, error = read_symbols(machine, view.info)
	}
	if error == .None {
		view.kernel, view.kernel_end = place_kernel_object(machine.kernel_object, view.info, view.symbols)
		report_other_kernel(machine, view.kernel)
	}
	if error != .None {
		destroy_kernel_view(&view)
	}
	return view, error
}

// Says once on stderr, where load_kernel_object reports a bad --symbols file, that the loaded kernel
// object places nothing because it is not the running kernel's, so names come from the exports.
@(private = "file")
report_other_kernel :: proc(machine: ^Machine, placed: []Placed_Symbol) {
	object := &machine.kernel_object
	if len(object.symbols) == 0 || placed != nil || object.reported {
		return
	}
	fmt.eprintln("--symbols: the kernel object is not the running kernel's; kernel names come from its exports")
	object.reported = true
}

destroy_kernel_view :: proc(view: ^Kernel_View) {
	delete(view.crash.name)
	delete(view.crash.backtrace)
	for task in view.tasks {
		delete(task.name)
	}
	delete(view.tasks)
	for symbol in view.symbols {
		delete(symbol.name)
	}
	delete(view.symbols)
	delete(view.kernel)
	view^ = {}
}

// The entries of live tasks, in id order, sharing the view's strings.
live_tasks :: proc(view: Kernel_View) -> []Task_Entry {
	live := make([dynamic]Task_Entry, 0, len(view.tasks))
	for task in view.tasks {
		if task.state != 0 {
			append(&live, task)
		}
	}
	return live[:]
}

@(private = "file")
read_crash_record :: proc(machine: ^Machine, info: Kernel_Info) -> (record: Crash_Record, error: Kernel_Error) {
	words := read_words(machine, info.crash_record, crash_words(info)) or_return
	defer delete(words)
	count := int(words[18])
	if count > CRASH_BACKTRACE || words[1] >= KERNEL_TASKS {
		return {}, .Corrupt_Record
	}
	frame := words[6:18]
	cause: u32
	if info.crash_version == CRASH_VERSION_V2 {
		cause = words[CRASH_WORDS]
		reason_code := cause & ~u32(0x100)
		if (frame[0] == 14 && (reason_code < 1 || reason_code > 7)) || (frame[0] != 14 && cause != 0) {
			return {}, .Corrupt_Record
		}
	}
	record = {
		words[0], words[1], decode_name(words[2:6]),
		frame[0], frame[1], frame[2], frame[3], frame[4], frame[5],
		frame[6], frame[7], frame[8], frame[9], frame[10], frame[11],
		make([]u32, count), info.crash_version, cause,
	}
	copy(record.backtrace, words[19:19 + count])
	return record, .None
}

@(private = "file")
read_tasks :: proc(machine: ^Machine, info: Kernel_Info) -> ([]Task_Entry, Kernel_Error) {
	words, error := read_words(machine, info.task_table, KERNEL_TASKS * TASK_WORDS)
	if error != .None {
		return nil, error
	}
	defer delete(words)
	tasks := make([]Task_Entry, KERNEL_TASKS)
	for &task, id in tasks {
		entry := words[id * TASK_WORDS:][:TASK_WORDS]
		task = {entry[0], entry[1], entry[2], decode_name(entry[3:7]), entry[7], entry[8], i32(entry[9]), entry[10]}
	}
	for task, id in tasks {
		if task.id != u32(id) || task.state >= TASK_STATES || task.priority >= TASK_PRIORITIES ||
		   task.heap_pages > pool_pages(info) || task.entry >= machine.ram_bytes {
			corrupt := Kernel_View{tasks = tasks}
			destroy_kernel_view(&corrupt)
			return nil, .Corrupt_Record
		}
	}
	return tasks, .None
}

@(private)
read_symbols :: proc(machine: ^Machine, info: Kernel_Info) -> ([]Kernel_Symbol, Kernel_Error) {
	count := int(info.symbol_count)
	words, error := read_words(machine, info.symbol_table, count * SYMBOL_WORDS)
	if error != .None {
		return nil, error
	}
	defer delete(words)
	symbols := make([]Kernel_Symbol, count)
	for &symbol, index in symbols {
		entry := words[index * SYMBOL_WORDS:][:SYMBOL_WORDS]
		symbol = {decode_name(entry[0:6]), entry[6], entry[7]}
	}
	for symbol, index in symbols {
		if symbol.shim != info.shim_block + 8 * u32(index) {
			corrupt := Kernel_View{symbols = symbols}
			destroy_kernel_view(&corrupt)
			return nil, .Corrupt_Record
		}
	}
	return symbols, .None
}

// Whether words 32-bit words from address are aligned and lie in RAM.
@(private)
fits :: proc(machine: ^Machine, address: u32, words: int) -> bool {
	return address % 4 == 0 && u64(address) + 4 * u64(words) <= u64(machine.ram_bytes)
}

// Reads count words through read_memory, at most MAX_ACCESS_COUNT at a time. The caller checked
// the range with fits, so a failure is a layout error. The result belongs to the caller.
@(private)
read_words :: proc(machine: ^Machine, address: u32, count: int) -> ([]u32, Kernel_Error) {
	words := make([]u32, count)
	for start := 0; start < count; start += MAX_ACCESS_COUNT {
		chunk := min(count - start, MAX_ACCESS_COUNT)
		values, error := read_memory(machine, address + 4 * u32(start), chunk, 4)
		if error != .None {
			delete(words)
			return nil, .Bad_Layout
		}
		copy(words[start:], values)
		delete(values)
	}
	return words, .None
}

// A NUL-padded name field as text: the bytes before the first NUL. A byte outside printable ASCII,
// a quote or a backslash shows as '?', so a name never needs escaping in a reply.
@(private = "file")
decode_name :: proc(words: []u32) -> string {
	builder := strings.builder_make()
	for word in words {
		for lane in u32(0)..<4 {
			character := byte(word >> (8 * lane))
			if character == 0 {
				return strings.to_string(builder)
			}
			printable := character >= ' ' && character <= '~' && character != '"' && character != '\\'
			strings.write_byte(&builder, character if printable else '?')
		}
	}
	return strings.to_string(builder)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
