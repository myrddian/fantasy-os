/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "core:fmt"
import "core:slice"
import "core:strings"
import "core:testing"
import bindings "cons32:simulator/bindings"
import "cons32:simulator/machine"

// Kernel records and symbols (kernel.odin) on the real kernel booted from the system disk, and
// the determinism of debugging a run.

// FAT v3 boot publishes the kernel info block before the first observation, about 10,500,000
// clocks in, a time that grows with the kernel image the boot decodes. A run-length budget,
// about twice that.
@(private)
KERNEL_INFO_CLOCKS :: 21_000_000

// A full boot reaches the shell.
@(private)
BOOT_CLOCKS :: 60_000_000

@(test)
kernel_view_of_the_booted_kernel :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, KERNEL_IMAGE, with_disk = true) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	testing.expect_value(t, advance(&v, BOOT_CLOCKS), Stop.Budget)
	pause(&v)
	state := kernel(&v)
	if !testing.expectf(t, state.valid, "kernel view invalid: %s", state.error) {
		return
	}
	testing.expect_value(t, state.error, "")
	testing.expect_value(t, state.crash.sequence, 0)
	names := make([dynamic]string, context.temp_allocator)
	for task in state.tasks {
		testing.expect(t, task.state != 0)
		append(&names, task.name)
	}
	testing.expectf(t, slice.contains(names[:], "SHELL"), "tasks %v", names)

	// The view is cached until the machine runs or memory changes.
	again := kernel(&v)
	testing.expect(t, raw_data(again.tasks) == raw_data(state.tasks))

	// Symbols resolve both ways, and disassembly labels each line with them.
	address, found := lookup(&v, "TaskRun")
	testing.expect(t, found && address != 0)
	_, unknown := lookup(&v, "NoSuchSymbol")
	testing.expect(t, !unknown)
	testing.expect_value(t, resolve(&v, address), "TaskRun+0")
	testing.expect_value(t, resolve(&v, address + 8), "TaskRun+8")
	testing.expect_value(t, resolve(&v, 0x00FFFFF0), "")
	lines := code(&v, address, 3)
	if testing.expect_value(t, len(lines), 3) {
		testing.expect_value(t, lines[0].symbol, "TaskRun+0")
		testing.expect_value(t, lines[1].symbol, resolve(&v, lines[1].address))
		testing.expect(t, strings.has_prefix(lines[2].symbol, "TaskRun+"))
	}
	for entry in backtrace(&v) {
		testing.expect_value(t, entry.symbol, resolve(&v, entry.frame.return_address))
	}
	for entry in data_stack(&v) {
		testing.expect_value(t, entry.symbol, resolve(&v, entry.value))
	}
}

@(test)
kernel_view_of_a_bare_image :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	state := kernel(&v)
	testing.expect(t, !state.valid)
	testing.expect(t, strings.contains(state.error, "no CONS-32 kernel"))
	testing.expect_value(t, len(state.tasks), 0)
	testing.expect_value(t, resolve(&v, 0x08), "")
	_, found := lookup(&v, "TaskRun")
	testing.expect(t, !found)

	// A memory write drops the cached view: with the magic in place the version is checked next.
	testing.expect_value(t, write_word(&v, machine.KERNEL_INFO_ADDRESS, machine.KERNEL_MAGIC), machine.Debug_Error.None)
	state = kernel(&v)
	testing.expect(t, !state.valid)
	testing.expect(t, strings.contains(state.error, "version"))
}

// A straight run of the kernel boot and one that is paused, stepped, stopped at a breakpoint,
// stepped over, run to an address and continued end in the same state at the same clock.
@(test)
debugging_does_not_change_the_run :: proc(t: ^testing.T) {
	straight: machine.Machine
	if !open_image(t, &straight, KERNEL_IMAGE, with_disk = true) {
		return
	}
	defer machine.destroy(&straight)
	for machine.inspect(&straight).clocks < BOOT_CLOCKS {
		remaining := BOOT_CLOCKS - machine.inspect(&straight).clocks
		machine.run_clocks(&straight, u32(min(remaining, machine.MAX_CLOCKS)))
	}
	parked := machine.inspect(&straight)
	// A timer interrupt can wake the idle task at the end of the boot budget.
	for _ in 0..<256 {
		if parked.phase == .Interrupt_Wait {
			break
		}
		machine.run_clocks(&straight, machine.MAX_CLOCKS)
		parked = machine.inspect(&straight)
	}
	if !testing.expect_value(t, parked.phase, bindings.Phase.Interrupt_Wait) {
		return
	}
	target := parked.native.ir_address
	final_clock := parked.clocks

	system: machine.Machine
	if !open_image(t, &system, KERNEL_IMAGE, with_disk = true) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	testing.expect_value(t, advance(&v, KERNEL_INFO_CLOCKS), Stop.Budget)
	pause(&v)
	testing.expect_value(t, step(&v, 50), Stop.None)
	testing.expect(t, set_breakpoint(&v, target))
	resume(&v)
	testing.expect_value(t, advance(&v, BOOT_CLOCKS / 2), Stop.Breakpoint)
	testing.expect_value(t, pc(&v), target)
	testing.expect(t, clear_breakpoint(&v, target))

	// Step into the wake handler, including its calls, then run to the idle wait again.
	calls := 0
	for index in 0..<128 {
		started := step_over(&v)
		if started == .Running {
			calls += 1
		}
		if stop := settle(&v, started, 20); stop != .None {
			testing.expectf(t, stop == .Budget, "step over stopped with %v", stop)
			pause(&v)
		}
		if index >= 19 && calls > 0 {
			break
		}
	}
	testing.expect(t, calls > 0)
	testing.expect_value(t, to(&v, target), Stop.None)
	testing.expect_value(t, pc(&v), target)
	testing.expect_value(t, system.breakpoints.count, 0)
	resume(&v)
	clocks := machine.inspect(&system).clocks
	if !testing.expect(t, clocks < final_clock) {
		return
	}
	testing.expect_value(t, advance(&v, u32(final_clock - clocks)), Stop.Budget)

	testing.expect(t, machine.inspect(&system) == machine.inspect(&straight))
	testing.expect_value(t, machine.inspect(&system).clocks, final_clock)
	testing.expect(t, slice.equal(system.ram, straight.ram))
}

// With the kernel object's symbols (--symbols build/kernel.o), addresses in the idle loop, the
// static boot, and in the scheduler's static take_highest resolve to them. Without, take_highest's
// resolves to an export below it, as it did before, and boot's to nothing: boot.c comes first in
// the kernel's text and exports nothing.
@(test)
kernel_object_names_static_functions :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	names := [?]string{"boot", "take_highest"}
	addresses: [len(names)]u32
	for with_object in ([?]bool{true, false}) {
		system: machine.Machine
		if !open_image(t, &system, KERNEL_IMAGE, with_disk = true) {
			return
		}
		defer machine.destroy(&system)
		if with_object {
			loaded := machine.load_kernel_object(&system, KERNEL_OBJECT)
			if !testing.expect_value(t, loaded, machine.Object_Error.None) {
				return
			}
		}
		v := make_view(&system)
		defer destroy(&v)
		testing.expect_value(t, advance(&v, KERNEL_INFO_CLOCKS), Stop.Budget)
		pause(&v)
		for name, index in names {
			if with_object {
				found: bool
				addresses[index], found = lookup(&v, name)
				testing.expectf(t, found, "%s not found", name)
				testing.expect_value(t, resolve(&v, addresses[index] + 8), fmt.tprintf("%s+8", name))
				continue
			}
			_, found := lookup(&v, name)
			testing.expect(t, !found)
			symbol := resolve(&v, addresses[index] + 8)
			if name == "boot" {
				testing.expectf(t, symbol == "", "%s: %q", name, symbol)
				continue
			}
			export := symbol[:max(strings.index_byte(symbol, '+'), 0)]
			_, exported := lookup(&v, export)
			testing.expectf(t, exported && export != name, "%s: %q", name, symbol)
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
