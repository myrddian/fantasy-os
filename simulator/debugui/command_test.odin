/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "core:os"
import "core:strings"
import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// The command line, the documentation line and the who line, on the debug view's fixtures and on
// the real kernel booted from the system disk. Paths are relative to the repository root.

@(private)
BOOT_CLOCKS :: 21_000_000 // a run-length budget, about twice the boot to the info block

@(private)
open_image :: proc(
	t: ^testing.T,
	system: ^machine.Machine,
	path: string,
	with_disk := false,
	config := machine.V1_CONFIG,
) -> bool {
	if !testing.expect(t, machine.init(system, config = config)) {
		return false
	}
	if with_disk && !testing.expect(t, machine.load_disk_file(system, "build/system.img")) {
		return false
	}
	data, error := os.read_entire_file(path, context.temp_allocator)
	if !testing.expectf(t, error == nil, "%s: %v", path, error) {
		return false
	}
	return testing.expect(t, machine.load_native(system, data))
}

@(private)
fixture :: proc(name: string) -> string {
	return fmt.tprintf("build/debugview/%s.c32n", name)
}

@(private)
expect_prefix :: proc(t: ^testing.T, got, prefix: string, loc := #caller_location) {
	testing.expectf(t, strings.has_prefix(got, prefix), "got %q, want prefix %q", got, prefix, loc = loc)
}

@(private)
expect_contains :: proc(t: ^testing.T, got, part: string, loc := #caller_location) {
	testing.expectf(t, strings.contains(got, part), "got %q, want it to contain %q", got, part, loc = loc)
}

@(test)
every_command_with_hex_addresses :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)

	expect_prefix(t, execute(&v, ui, "break 06"), "breakpoint set at 00000006")
	testing.expect(t, debugview.has_breakpoint(&v, 0x06))
	expect_prefix(t, execute(&v, ui, "break 0x08"), "breakpoint set at 00000008")
	expect_prefix(t, execute(&v, ui, "clear 08"), "breakpoint cleared at 00000008")
	testing.expect(t, !debugview.has_breakpoint(&v, 0x08))
	expect_prefix(t, execute(&v, ui, "clear 08"), "clear: no breakpoint")
	expect_prefix(t, execute(&v, ui, "break 15"), "break: cannot set")

	expect_prefix(t, execute(&v, ui, "step"), "stepped 1, PC")
	expect_prefix(t, execute(&v, ui, "step 2"), "stepped 2, PC 00000006") // the CALL, then the breakpoint
	expect_prefix(t, execute(&v, ui, "over"), "stepped, PC")
	expect_prefix(t, execute(&v, ui, "go 0x10"), "running to 00000010")
	testing.expect(t, debugview.pending(&v))
	expect_prefix(t, execute(&v, ui, "pause"), "paused at")
	testing.expect(t, v.paused && !debugview.pending(&v))
	expect_prefix(t, execute(&v, ui, "run"), "running")
	testing.expect(t, !v.paused)

	expect_prefix(t, execute(&v, ui, "mem 1000"), "memory at 00001000")
	testing.expect_value(t, ui.show_memory, Show_Request{true, 0x1000})
	expect_prefix(t, execute(&v, ui, "dis 0x20"), "disassembly at 00000020")
	testing.expect_value(t, ui.show_code, Show_Request{true, 0x20})
	testing.expect_value(t, execute(&v, ui, "   "), "")
}

@(test)
over_reports_a_pending_target_and_go_rejects_misaligned :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)

	execute(&v, ui, "step 2") // LIT 3, and the CALL is dispatched
	testing.expect_value(t, machine.inspect(&system).native.ir_address, 2)
	testing.expect_value(t, execute(&v, ui, "over"), "stepping over")
	testing.expect(t, debugview.pending(&v) && v.target.kind == .Over)
	execute(&v, ui, "pause")
	expect_prefix(t, execute(&v, ui, "go 3"), "invalid:")
	expect_prefix(t, execute(&v, ui, "go 0x7FFFFFFC"), "invalid:")
	testing.expect(t, !debugview.pending(&v))
}

@(test)
invalid_commands_are_errors :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)

	expect_prefix(t, execute(&v, ui, "step 0"), "step: the count must be")
	expect_prefix(t, execute(&v, ui, "step -3"), "step: the count must be")
	expect_prefix(t, execute(&v, ui, "step x"), "step: \"x\" is not")
	expect_prefix(t, execute(&v, ui, "step 1 2"), "usage: step")
	expect_prefix(t, execute(&v, ui, "break"), "usage: break ADDR")
	expect_prefix(t, execute(&v, ui, "break 0xZZ"), "\"0xZZ\" is not a 32-bit hex")
	expect_prefix(t, execute(&v, ui, "mem 123456789"), "\"123456789\" is not a 32-bit hex")
	expect_prefix(t, execute(&v, ui, "mem 12G"), "unknown symbol \"12G\"")
	expect_prefix(t, execute(&v, ui, "dis nosuch"), "unknown symbol \"nosuch\"")
	expect_prefix(t, execute(&v, ui, "go nosuch"), "unknown symbol")
	expect_prefix(t, execute(&v, ui, "frobnicate"), "unknown command")
	expect_prefix(t, execute(&v, ui, "run now"), "usage: run")
	testing.expect_value(t, machine.inspect(&system).clocks, 0) // nothing ran
	testing.expect(t, !ui.show_memory.pending && !ui.show_code.pending)
}

@(test)
commands_take_kernel_symbols :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, "build/kernel.c32n", with_disk = true) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)

	testing.expect_value(t, debugview.advance(&v, BOOT_CLOCKS), debugview.Stop.Budget)
	debugview.pause(&v)
	address, found := debugview.lookup(&v, "TaskRun")
	if !testing.expect(t, found) {
		return
	}
	expect_prefix(t, execute(&v, ui, "break TaskRun"), fmt.tprintf("breakpoint set at %08X", address))
	testing.expect(t, debugview.has_breakpoint(&v, address))
	expect_prefix(t, execute(&v, ui, "clear TaskRun"), "breakpoint cleared")
	expect_prefix(t, execute(&v, ui, "mem TaskRun"), "memory at")
	testing.expect_value(t, ui.show_memory, Show_Request{true, address})
	execute(&v, ui, "dis TaskRun")
	testing.expect_value(t, ui.show_code, Show_Request{true, address})
	expect_prefix(t, execute(&v, ui, "go TaskRun"), "running to")
	testing.expect_value(t, v.target.address, address)
	expect_prefix(t, execute(&v, ui, "go NoSuchSymbol"), "unknown symbol")
}

// With the kernel object's symbols, break takes a static kernel function's name, here the
// scheduler's take_highest, and the run stops there.
@(test)
break_takes_a_static_kernel_function :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, "build/kernel.c32n", with_disk = true) {
		return
	}
	defer machine.destroy(&system)
	loaded := machine.load_kernel_object(&system, "build/kernel.o")
	if !testing.expect_value(t, loaded, machine.Object_Error.None) {
		return
	}
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)

	testing.expect_value(t, debugview.advance(&v, BOOT_CLOCKS), debugview.Stop.Budget)
	debugview.pause(&v)
	address, found := debugview.lookup(&v, "take_highest")
	if !testing.expect(t, found) {
		return
	}
	set := execute(&v, ui, "break take_highest")
	expect_contains(t, set, fmt.tprintf("breakpoint set at %08X", address))
	debugview.resume(&v)
	testing.expect_value(t, debugview.advance(&v, BOOT_CLOCKS), debugview.Stop.Breakpoint)
	testing.expect_value(t, machine.inspect(&system).native.ir_address, address)
	testing.expect_value(t, debugview.resolve(&v, address), "take_highest+0")
}

@(test)
hex_looking_tokens_are_hex_and_at_forces_a_symbol :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, "build/kernel.c32n", with_disk = true) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)
	debugview.advance(&v, BOOT_CLOCKS)
	debugview.pause(&v)

	// ADD, BEEF and CAFE are numbers whatever the symbols are.
	expect_prefix(t, execute(&v, ui, "mem ADD"), "memory at 00000ADD")
	testing.expect_value(t, ui.show_memory, Show_Request{true, 0xADD})
	execute(&v, ui, "mem beef")
	testing.expect_value(t, ui.show_memory, Show_Request{true, 0xBEEF})
	address, _ := debugview.lookup(&v, "TaskRun")
	execute(&v, ui, "dis @TaskRun")
	testing.expect_value(t, ui.show_code, Show_Request{true, address})
	expect_contains(t, execute(&v, ui, "break @TaskRun"), "TaskRun+0")
	expect_prefix(t, execute(&v, ui, "dis @NoSuchSymbol"), "unknown symbol \"NoSuchSymbol\"")
	expect_prefix(t, execute(&v, ui, "dis @BEEF"), "unknown symbol \"BEEF\"")
	expect_prefix(t, execute(&v, ui, "dis zzNoSuch"), "unknown symbol")
}

@(test)
help_lists_the_commands_and_the_address_rule :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)
	text := fmt.tprintf("%s %s", execute(&v, ui, "help"), execute(&v, ui, "help 2"))
	for word in ([]string{"run", "pause", "step [n]", "over", "go", "break", "clear", "mem", "dis", "hex", "@name"}) {
		expect_contains(t, text, word)
	}
	for page in HELP_PAGES {
		testing.expectf(t, len(page) <= HELP_COLUMNS, "%q is wider than %d columns", page, HELP_COLUMNS)
	}
	expect_contains(t, execute(&v, ui, "help"), "help 2")
	testing.expect_value(t, execute(&v, ui, "help 3"), "usage: help [2]")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
