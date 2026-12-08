/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// The Tasks pane's crash rows on a kernel built by hand in RAM, laid out as spec/abi/kernel-v1.md
// gives it (and as simulator/machine/kernel_view_test.odin builds it): BADPTR, task 3, crashed in
// its block at 00402000 and has ended.

@(private = "file")
CRASH :: 0x00010000
@(private = "file")
TASKS :: 0x00011000
@(private = "file")
SYMBOLS :: 0x00012000

@(private = "file")
put :: proc(t: ^testing.T, system: ^machine.Machine, address: u32, words: ..u32, loc := #caller_location) {
	testing.expect_value(t, machine.write_memory(system, address, words, 4), machine.Debug_Error.None, loc = loc)
}

@(private = "file")
put_name :: proc(t: ^testing.T, system: ^machine.Machine, address: u32, name: string) {
	bytes := make([]u32, len(name), context.temp_allocator)
	for index in 0 ..< len(name) {
		bytes[index] = u32(name[index])
	}
	testing.expect_value(t, machine.write_memory(system, address, bytes, 1), machine.Debug_Error.None)
}

@(private = "file")
put_task :: proc(t: ^testing.T, system: ^machine.Machine, id, state: u32, name: string, entry: u32) {
	address := TASKS + 64 * id
	put(t, system, address, id, state, 1, 0, 0, 0, 0)
	put_name(t, system, address + 12, name)
	put(t, system, address + 28, 0, entry, 0, 1)
}

@(private = "file")
put_crashed_kernel :: proc(t: ^testing.T, system: ^machine.Machine) {
	put(t, system, machine.KERNEL_INFO_ADDRESS_V1, machine.KERNEL_MAGIC, 1, CRASH, TASKS, 64, SYMBOLS, 1, 1024, 2, 77)
	put_name(t, system, SYMBOLS, "Print")
	put(t, system, SYMBOLS + 24, machine.V1_SHIM_BLOCK, 0x2000)
	for id in u32(0) ..< 64 {
		put(t, system, TASKS + 64 * id, id)
		put(t, system, TASKS + 64 * id + 36, 0xFFFFFFFF)
	}
	put_task(t, system, 0, 2, "idle", 0x1800)
	put_task(t, system, 2, 1, "SHELL", 0x00400800)
	put_task(t, system, 3, 0, "BADPTR", 0x00402000)
	put(t, system, CRASH, 1, 3)
	put_name(t, system, CRASH + 8, "BADPTR")
	put(t, system, CRASH + 24, 12, 0x00402010, 0x00402014, 0x00E0FFF8, 0x00F0FFF0, 0x00F0FFE8,
		0x00E0C000, 0x00E10000, 0x00F0C000, 0x00F10000, 1, 0x01000000, 2, 0x00402008, 0x2010)
}

@(test)
crash_rows_name_the_crashed_program_not_a_later_one :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.pause(&b.view)
	put_crashed_kernel(t, &b.system)
	debugview.invalidate(&b.view)
	bench_frame(&b)
	tasks := pane_text(&b, .Tasks)
	row := expect_row(t, tasks, "last crash #1")
	if row < 0 {
		return
	}
	testing.expect_value(t, tasks[row], "last crash #1  task 3 BADPTR  reason 12  PC 00402010 BADPTR+16")
	testing.expect_value(t, tasks[row + 1], "  NPC 00402014  FAULT_ADDRESS 01000000")
	testing.expect_value(t, tasks[row + 2], "  DSP 00E0FFF8  RSP 00F0FFF0  FP 00F0FFE8")
	testing.expect_value(t, tasks[row + 3], "  backtrace 00402008 BADPTR+8, 00002010 Print+16")

	// PATCHME now runs in BADPTR's freed block. The live resolver names it there, but the crash
	// keeps the name of what crashed.
	put_task(t, &b.system, 5, 3, "PATCHME", 0x00402000)
	debugview.invalidate(&b.view)
	testing.expect_value(t, debugview.resolve(&b.view, 0x00402010), "PATCHME+16")
	bench_frame(&b)
	tasks = pane_text(&b, .Tasks)
	expect_row(t, tasks, "PC 00402010 BADPTR+16")
	expect_row(t, tasks, "  backtrace 00402008 BADPTR+8, 00002010 Print+16")
	testing.expect_value(t, find_row(tasks, "PATCHME+"), -1)
	expect_row(t, tasks, " 5 blocked  interactive PATCHME")
}

// The real crash: the kernel boots from the system disk, the shell runs /BIN/TST/BADPTR, whose load
// from 01000000 traps with a bus error (reason 12), and the Tasks pane shows the kernel's record.
@(test)
crash_rows_of_the_real_badptr :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, "build/kernel.c32n", with_disk = true) {
		return
	}
	// Boot, mount the disk and load /BIN/SHELL, as tests/integration/kernel/debug.sh does.
	testing.expect_value(t, debugview.advance(&b.view, 60_000_000), debugview.Stop.Budget)
	_, typed := machine.type_text(&b.system, "run /BIN/TST/BADPTR\n")
	testing.expect(t, typed)
	testing.expect_value(t, debugview.advance(&b.view, 10_000_000), debugview.Stop.Budget)
	debugview.pause(&b.view)
	bench_frame(&b)
	tasks := pane_text(&b, .Tasks)
	row := expect_row(t, tasks, "last crash #1  task ")
	if row < 0 {
		return
	}
	expect_contains(t, tasks[row], " BADPTR  reason 12  PC ")
	expect_contains(t, tasks[row], " BADPTR+")
	expect_contains(t, tasks[row + 1], "FAULT_ADDRESS 01000000")
	expect_prefix(t, tasks[row + 3], "  backtrace ")
	expect_contains(t, tasks[row + 3], " BADPTR+")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
