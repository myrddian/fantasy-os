/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"

// Kernel records of the debugger (kernel_view.odin), decoded from records built by hand in RAM as
// spec/abi/kernel-v1.md lays them out, the layout of an older snapshot, which host tools still
// read. kernel_symbols_test.odin shares the builders, and kernel_info_test.odin builds a v2 kernel.

@(private)
TEST_CRASH :: 0x00010000
@(private)
TEST_TASKS :: 0x00011000
@(private)
TEST_SYMBOLS :: 0x00012000

@(private)
put :: proc(t: ^testing.T, system: ^Machine, address: u32, words: ..u32, loc := #caller_location) {
	testing.expect_value(t, write_memory(system, address, words, 4), Debug_Error.None, loc = loc)
}

@(private)
put_name :: proc(t: ^testing.T, system: ^Machine, address: u32, name: string, loc := #caller_location) {
	bytes := make([]u32, len(name))
	defer delete(bytes)
	for index in 0..<len(name) {
		bytes[index] = u32(name[index])
	}
	testing.expect_value(t, write_memory(system, address, bytes, 1), Debug_Error.None, loc = loc)
}

@(private)
put_info :: proc(t: ^testing.T, system: ^Machine, symbol_count: u32) {
	put(t, system, KERNEL_INFO_ADDRESS_V1, KERNEL_MAGIC, 1, TEST_CRASH, TEST_TASKS, 64, TEST_SYMBOLS, symbol_count,
		1024, 2, 77)
}

@(private)
put_task :: proc(t: ^testing.T, system: ^Machine, id, state, priority: u32, name: string, pages, entry: u32) {
	address := TEST_TASKS + 64 * id
	put(t, system, address, id, state, priority, 0, 0, 0, 0)
	put_name(t, system, address + 12, name)
	put(t, system, address + 28, pages, entry, 0, 1)
}

@(private)
put_symbol :: proc(t: ^testing.T, system: ^Machine, index: u32, name: string, target: u32) {
	address := TEST_SYMBOLS + 32 * index
	put_name(t, system, address, name)
	put(t, system, address + 24, V1_SHIM_BLOCK + 8 * index, target)
}

// A booted v1 kernel at 0: four symbols, one of them withdrawn and one exported by a program, three live
// tasks, and two ended tasks that ran in the same code-area block. BADPTR crashed there.
@(private)
put_kernel :: proc(t: ^testing.T, system: ^Machine) {
	put_info(t, system, 4)
	put_symbol(t, system, 0, "Print", 0x2000)
	put_symbol(t, system, 1, "malloc", 0x3000)
	put_symbol(t, system, 2, "Hook", 0x00401000)
	put_symbol(t, system, 3, "Gone", 0)
	for id in u32(0)..<64 {
		put(t, system, TEST_TASKS + 64 * id, id)
		put(t, system, TEST_TASKS + 64 * id + 36, 0xFFFFFFFF)
	}
	put_task(t, system, 0, 2, 2, "idle", 0, 0x1800)
	put_task(t, system, 1, 3, 0, "kernel", 0, 0x1900)
	put_task(t, system, 2, 1, 1, "SHELL", 16, 0x00400800)
	put_task(t, system, 3, 0, 1, "BADPTR", 0, 0x00402000)
	put_task(t, system, 4, 0, 1, "HELLO", 0, 0x00402000)
	put(t, system, TEST_CRASH, 1, 3)
	put_name(t, system, TEST_CRASH + 8, "BADPTR")
	put(t, system, TEST_CRASH + 24, 12, 0x00402010, 0x00402014, 0x00E0FFF8, 0x00F0FFF0, 0x00F0FFE8,
		0x00E0C000, 0x00E10000, 0x00F0C000, 0x00F10000, 1, 0x01000000, 2, 0x00402008, 0x2010)
}

@(test)
kernel_records_decode :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_kernel(t, &system)

	view, error := read_kernel_view(&system)
	defer destroy_kernel_view(&view)
	if !testing.expect_value(t, error, Kernel_Error.None) {
		return
	}
	testing.expect_value(t, view.info, Kernel_Info{1, TEST_CRASH, TEST_TASKS, 64, TEST_SYMBOLS, 4, 1024, 2, 77,
		V1_POOL_START, V1_POOL_END, system.ram_bytes, V1_SHIM_BLOCK, 0, 0})
	if testing.expect_value(t, len(view.symbols), 4) {
		testing.expect_value(t, view.symbols[1], Kernel_Symbol{"malloc", 0x00400008, 0x3000})
		testing.expect_value(t, view.symbols[3], Kernel_Symbol{"Gone", 0x00400018, 0})
	}
	live := live_tasks(view)
	defer delete(live)
	if testing.expect_value(t, len(live), 3) {
		testing.expect_value(t, live[0], Task_Entry{0, 2, 2, "idle", 0, 0x1800, 0, 1})
		testing.expect_value(t, live[2], Task_Entry{2, 1, 1, "SHELL", 16, 0x00400800, 0, 1})
	}
	testing.expect_value(t, view.tasks[5].exit_code, -1)

	crash := view.crash
	testing.expect(t, crash.sequence == 1 && crash.task == 3 && crash.name == "BADPTR")
	testing.expect(t, crash.reason == 12 && crash.pc == 0x00402010 && crash.fault_address == 0x01000000)
	testing.expect(t, crash.ie == 1 && crash.fp == 0x00F0FFE8 && crash.rs_base == 0x00F10000)
	testing.expect(t, len(crash.backtrace) == 2 && crash.backtrace[0] == 0x00402008 && crash.backtrace[1] == 0x2010)

	// A name is cut at its NUL, and a byte that would need escaping in a reply shows as '?'.
	put_name(t, &system, TEST_SYMBOLS + 32 * 3, "G\"o\x01\\\x00ne")
	odd, odd_error := read_kernel_view(&system)
	defer destroy_kernel_view(&odd)
	testing.expect(t, odd_error == .None && odd.symbols[3].name == "G?o??")
}

@(test)
kernel_view_rejects_bad_records :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	_, error := read_kernel_view(&system)
	testing.expect_value(t, error, Kernel_Error.No_Kernel)

	put_kernel(t, &system)
	Case :: struct {
		address, word: u32,
		error:         Kernel_Error,
	}
	cases := [?]Case{
		{KERNEL_INFO_ADDRESS_V1, 0x4B323344, .No_Kernel},
		{KERNEL_INFO_ADDRESS_V1 + 4, 2, .Bad_Version},
		{KERNEL_INFO_ADDRESS_V1 + 8, TEST_CRASH + 2, .Bad_Layout},
		{KERNEL_INFO_ADDRESS_V1 + 8, 0x00FFFFC0, .Bad_Layout},
		{KERNEL_INFO_ADDRESS_V1 + 16, 63, .Bad_Layout},
		// A symbol table cut off by the end of RAM, and a count above the capacity.
		{KERNEL_INFO_ADDRESS_V1 + 20, 0x00FFFFC0, .Truncated_Symbols},
		{KERNEL_INFO_ADDRESS_V1 + 24, 1025, .Truncated_Symbols},
		{TEST_TASKS + 64 * 9, 8, .Corrupt_Record},
		{TEST_TASKS + 64 * 2 + 4, 6, .Corrupt_Record}, // states run 0 (free) to 5 (held)
		{TEST_TASKS + 64 * 2 + 8, 3, .Corrupt_Record},
		{TEST_TASKS + 64 * 2 + 28, 1025, .Corrupt_Record},
		{TEST_TASKS + 64 * 2 + 32, 0x01000000, .Corrupt_Record},
		{KERNEL_INFO_ADDRESS_V1 + 32, 64, .Corrupt_Record},
		{TEST_CRASH + 72, 14, .Corrupt_Record},
		{TEST_CRASH + 4, 64, .Corrupt_Record},
		{KERNEL_INFO_ADDRESS_V1 + 28, 1025, .Bad_Layout},
		{TEST_SYMBOLS + 32 + 24, V1_SHIM_BLOCK, .Corrupt_Record},
	}
	for item in cases {
		before, _ := read_memory(&system, item.address, 1, 4)
		defer delete(before)
		put(t, &system, item.address, item.word)
		view, view_error := read_kernel_view(&system)
		testing.expectf(t, view_error == item.error, "%08x = %08x: %v", item.address, item.word, view_error)
		destroy_kernel_view(&view)
		put(t, &system, item.address, before[0])
	}
	view, restored := read_kernel_view(&system)
	destroy_kernel_view(&view)
	testing.expect_value(t, restored, Kernel_Error.None)
}

// A trap in the handler while the frame is still busy is a double fault: the CPU halts and
// STATUS stays 1, so the report shows a delivery in progress with the first trap's frame.
@(test)
crash_report_shows_delivery_in_progress :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	quiet := read_crash_report(&system)
	testing.expect(t, !quiet.in_delivery && quiet.kernel == .No_Kernel)

	b: Builder
	install(&b)
	mark(&b, "trap")
	op(&b, .DROP) // empty stack: reason 1
	mark(&b, "handler")
	op(&b, .DROP) // the trap stack is empty too
	pc := b.labels["trap"]
	state := run_native(t, &system, finish(&b), 20_000_000)
	testing.expect(t, state.phase == .Halted || state.phase == .Faulted)

	report := read_crash_report(&system)
	defer destroy_kernel_view(&report.view)
	testing.expect(t, report.in_delivery)
	testing.expect(t, report.frame.status == 1 && report.frame.reason == 1 && report.frame.pc == pc)
	testing.expect_value(t, report.state.phase, state.phase)
	testing.expect_value(t, report.kernel, Kernel_Error.No_Kernel)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
