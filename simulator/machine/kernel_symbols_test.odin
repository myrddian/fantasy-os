/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"

// Address resolution of the debugger (kernel_symbols.odin) against the hand-built kernel of
// kernel_view_test.odin.

@(test)
kernel_addresses_resolve :: proc(t: ^testing.T) {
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

	Case :: struct {
		address: u32,
		place:   Symbol_Place,
	}
	cases := [?]Case{
		// A shim belongs to its entry, withdrawn or not, and the offset is from the shim.
		{0x00400004, {"Print", 4, .Shim, 0x00400000, 0x2000, 0}},
		{0x0040001C, {"Gone", 4, .Shim, 0x00400018, 0, 0}},
		// The kernel image: the exported function with the highest target at or below.
		{0x2010, {"Print", 0x10, .Function, 0x00400000, 0x2000, 0}},
		{0x3000, {"malloc", 0, .Function, 0x00400008, 0x3000, 0}},
		// The code area: a program's export, a live task's program and the crashed task's,
		// which wins over an ended task whose block it reused.
		{0x00401004, {"Hook", 4, .Function, 0x00400010, 0x00401000, 0}},
		{0x00400900, {"SHELL", 0x100, .Program, 0, 0x00400800, 2}},
		{0x00402008, {"BADPTR", 8, .Program, 0, 0x00402000, 3}},
	}
	for item in cases {
		place, found := resolve_address(view, item.address)
		testing.expectf(t, found && place == item.place, "%08x: %v %v", item.address, found, place)
	}
	// Below the first export, past the kernel image (the lowest record), between the used shims
	// and the first program, and outside the code area, nothing fits.
	for address in ([?]u32{0x100, TEST_CRASH, 0x00400020, 0x00800000, 0x01000000}) {
		_, found := resolve_address(view, address)
		testing.expectf(t, !found, "%08x resolved", address)
	}

	symbol, found := find_symbol(view, "malloc")
	testing.expect(t, found && symbol == Kernel_Symbol{"malloc", 0x00400008, 0x3000})
	gone, gone_found := find_symbol(view, "Gone")
	testing.expect(t, gone_found && gone.target == 0)
	_, missing := find_symbol(view, "Nope")
	testing.expect(t, !missing)
}

// The crash record's addresses resolve as they were at the crash: to the crashed program only,
// never to a program loaded later, and to nothing once the crashed task's entry is gone.
@(test)
crash_addresses_resolve :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_kernel(t, &system)

	Case :: struct {
		address: u32,
		place:   Symbol_Place,
		found:   bool,
	}
	check :: proc(t: ^testing.T, system: ^Machine, crash: bool, cases: []Case, loc := #caller_location) {
		view, error := read_kernel_view(system)
		defer destroy_kernel_view(&view)
		testing.expect_value(t, error, Kernel_Error.None, loc = loc)
		for item in cases {
			place, found := resolve_address(view, item.address)
			if crash {
				place, found = resolve_crash_address(view, item.address)
			}
			testing.expectf(t, found == item.found && place == item.place, "%v %08x: %v %v", crash, item.address,
				found, place, loc = loc)
		}
	}
	badptr := Symbol_Place{"BADPTR", 8, .Program, 0, 0x00402000, 3}
	// Shims and the kernel image resolve as ever. In the code area only the crashed program is named.
	check(t, &system, true, {
		{0x00402008, badptr, true},
		{0x00400004, {"Print", 4, .Shim, 0x00400000, 0x2000, 0}, true},
		{0x2010, {"Print", 0x10, .Function, 0x00400000, 0x2000, 0}, true},
		{0x00400900, {}, false},
		{0x00401004, {}, false},
	})

	// PATCHME now runs in BADPTR's freed block. A lookup shows what is there now, the crash what
	// was there then.
	put_task(t, &system, 5, 3, 1, "PATCHME", 16, 0x00402000)
	check(t, &system, false, {{0x00402008, {"PATCHME", 8, .Program, 0, 0x00402000, 5}, true}})
	check(t, &system, true, {{0x00402008, badptr, true}})

	// A program loaded between the crashed entry and the address may hold it, so it is unknown.
	put_task(t, &system, 6, 1, 2, "LATER", 1, 0x00402004)
	check(t, &system, true, {{0x00402008, {}, false}, {0x00402002, {"BADPTR", 2, .Program, 0, 0x00402000, 3}, true}})
	put(t, &system, TEST_TASKS + 64 * 6 + 4, 0)

	// Once the crashed task's id is used again, or its name differs, its entry is not the crash's.
	put_task(t, &system, 3, 1, 1, "NEW", 16, 0x00402000)
	check(t, &system, true, {{0x00402008, {}, false}})
	check(t, &system, false, {{0x00402008, {"NEW", 8, .Program, 0, 0x00402000, 3}, true}})
	put_task(t, &system, 3, 0, 1, "OTHER", 0, 0x00402000)
	check(t, &system, true, {{0x00402008, {}, false}})
	check(t, &system, false, {{0x00402008, {"PATCHME", 8, .Program, 0, 0x00402000, 5}, true}})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
