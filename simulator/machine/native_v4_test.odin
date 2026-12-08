/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:strings"
import "core:testing"
import "cons32:native"
import cpu "cons32:simulator/bindings"

// Native ISA v4 (spec/isa/native-v4.md): the reset layout follows the RAM size T.

MIB :: 0x00100000

@(private = "file")
halt_image :: proc() -> []byte {
	b: Builder
	op(&b, .HALT)
	return finish(&b)
}

// Runs a v4 HALT on a machine of ram_mib MiB and checks the layout for T = ram_mib MiB.
@(private = "file")
expect_v4_layout :: proc(t: ^testing.T, ram_mib: u32, loc := #caller_location) {
	system: Machine
	top := ram_mib * MIB
	if !testing.expect(t, init(&system, ram_bytes = top), loc = loc) {
		return
	}
	defer destroy(&system)
	state := run_native(t, &system, halt_image())
	testing.expect_value(t, state.phase, cpu.Phase.Halted, loc)
	testing.expect_value(t, system.version, 6, loc)
	testing.expect_value(t, state.native.dsp, top - MIB, loc)
	testing.expect_value(t, state.native.rsp, top, loc)
	testing.expect_value(t, state.native.ds_limit, top - 2 * MIB, loc)
	testing.expect_value(t, state.native.ds_base, top - MIB, loc)
	testing.expect_value(t, state.native.rs_limit, top - MIB, loc)
	testing.expect_value(t, state.native.rs_base, top, loc)
	// A3 HP, A7 heap start, A9 and M9 heap end: an empty pair heap at T - 2 MiB.
	testing.expect_value(t, state.a[3], top - 2 * MIB, loc)
	testing.expect_value(t, state.a[7], top - 2 * MIB, loc)
	testing.expect_value(t, state.a[9], top - 2 * MIB, loc)
	testing.expect_value(t, state.m[9], top - 2 * MIB, loc)
	testing.expect_value(t, state.a[12], top, loc)
	// A14-A17 copy DS_LIMIT, DS_BASE, RS_LIMIT and RS_BASE.
	buffer: [4]u32
	copies, ok := read_scratch(&system, .A, 14, 4, buffer[:])
	testing.expect(t, ok, loc = loc)
	testing.expect_value(t, copies[0], top - 2 * MIB, loc)
	testing.expect_value(t, copies[1], top - MIB, loc)
	testing.expect_value(t, copies[2], top - MIB, loc)
	testing.expect_value(t, copies[3], top, loc)
}

@(test)
v4_layout_follows_ram_size :: proc(t: ^testing.T) {
	expect_v4_layout(t, 16)
	expect_v4_layout(t, 32)
	expect_v4_layout(t, 256)
}

// The empty pair heap makes the first CONS trap with reason 5.
@(test)
v4_cons_traps_on_empty_pair_heap :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b: Builder
	lit(&b, 1)
	lit(&b, 2)
	op(&b, .CONS, .HALT)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Faulted)
	testing.expect_value(t, state.fault, cpu.Fault.Micro_Trap)
	testing.expect_value(t, (state.instruction >> 45) & 255, 5)
}

// A v4 image fills RAM up to T - 2 MiB at most. A larger one is rejected, the machine is left
// alone, and native_load_error names both sizes.
@(test)
v4_image_end_limit :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	image := make([]byte, native.HEADER_BYTES + 14 * MIB + 4)
	defer delete(image)
	copy(image, native.HEADER_V6)
	testing.expect(t, !load_native(&system, image))
	testing.expect_value(t, system.version, 6)
	message := native_load_error(&system, image)
	testing.expectf(t, strings.contains(message, "14680068 bytes"), "message: %s", message)
	testing.expectf(t, strings.contains(message, "14680064 bytes"), "message: %s", message)

	fits := image[:native.HEADER_BYTES + 14 * MIB]
	testing.expect(t, load_native(&system, fits))
	testing.expect_value(t, system.version, 6)
	testing.expect_value(t, native_load_error(&system, image[:9]), "invalid CONS-32 native image")
}

// A v4 snapshot restores into a machine of the same RAM size and completes identically.
@(test)
v4_snapshot_restores :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system, ram_bytes = 32 * MIB)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork, ram_bytes = 32 * MIB)) {
		return
	}
	defer destroy(&fork)
	b: Builder
	with(&b, .RDCTX, 2)
	with(&b, .RDCTX, 5)
	op(&b, .SUB, .HALT)
	image := finish(&b)
	defer delete(image)
	testing.expect(t, load_native(&system, image))
	snapshot := make([]byte, snapshot_size(&system))
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect(t, restore_snapshot(&fork, snapshot))
	expected, _ := run_clocks(&system, 2000)
	actual, _ := run_clocks(&fork, 2000)
	testing.expect_value(t, expected.state.phase, cpu.Phase.Halted)
	testing.expect(t, expected == actual)
	tos, _ := native_tos(&fork)
	testing.expect_value(t, tos, neg(-2 * MIB))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
