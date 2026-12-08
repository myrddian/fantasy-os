/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// CPU lock waits across queue entries (peripherals v11, ADR 0030 §6), through the machine loop
// and so its quiet-edge fast path. During a queue only the running entry's locks apply, so a
// CPU store into an entry's destination waits until the bus transaction after that entry's
// completion edge, which is fetch edge 0 of the next entry, 47 edges before that entry locks
// again. The store neither traps nor starves, and the next entry's pixels win where it overlaps.

// Entry 1 fills rows 0-15 of the draw page: 32 + 8 × 16 + 2 × 16 × 512 edges.
@(private = "file")
WIDE_FILL_EDGES :: u32(16_544)
@(private = "file")
STORE_ADDRESS :: SIGNAL_DRAW + 4

// Spins about a thousand edges of quiet loop, stores into row 0, then spins for good.
@(private = "file")
lock_program :: proc(system: ^Machine) -> bool {
	b := Builder{}
	lit(&b, 200)
	mark(&b, "delay")
	lit(&b, 1)
	op(&b, .SUB, .DUP)
	branch(&b, .JZ, "store")
	branch(&b, .JMP, "delay")
	mark(&b, "store")
	op(&b, .DROP)
	lit(&b, 0x11223344)
	lit(&b, STORE_ADDRESS)
	op(&b, .STORE)
	mark(&b, "spin")
	branch(&b, .JMP, "spin")
	image := finish(&b)
	defer delete(image)
	return load_native(system, image)
}

@(private = "file")
run_to :: proc(system: ^Machine, clocks: u32) {
	for left := clocks; left > 0; {
		step := min(left, MAX_CLOCKS)
		run_clocks(system, step)
		left -= step
	}
}

@(private = "file")
expect_waiting :: proc(t: ^testing.T, system: ^Machine, loc := #caller_location) {
	state := inspect(system)
	testing.expect_value(t, state.phase, cpu.Phase.Bus_Wait, loc)
	testing.expect_value(t, state.fault, cpu.Fault.None, loc)
}

@(test)
cpu_store_waits_for_the_running_queue_entry_only :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, lock_program(&system)) {
		return
	}
	devices := &system.devices[0]
	signal_buffered(t, devices)
	wide := Descriptor{0, SIGNAL_DRAW, 0, 0, 0, 0, 16 << 16 | 1024, 0x21, 0, 0, 2, 0}
	entries := [2]Descriptor{wide, queue_fill(0, 0, 0x77)}
	queue_chain(t, devices, entries[:])
	signal_reg(t, devices, QUEUE_REG, queue_descriptor_at(0))

	// Entry 1 is admitted on the 48th machine edge and retires on edge 48 + C1.
	retire := QUEUE_FETCH_EDGES + WIDE_FILL_EDGES
	run_to(&system, 8000)
	expect_waiting(t, &system)
	run_to(&system, retire - 8000)
	expect_waiting(t, &system)
	testing.expect_value(t, queue_status(devices), u32(1) << 16 | 1)

	// The store completes on the next edge, fetch edge 0 of entry 2, before entry 2 locks.
	run_clocks(&system, 1)
	state := inspect(&system)
	testing.expect(t, state.phase != .Bus_Wait)
	testing.expect_value(t, state.fault, cpu.Fault.None)
	testing.expect_value(t, state.native.fault_count, u32(0))
	testing.expect_value(t, u32(signal_read(devices, STORE_ADDRESS)), u32(0x11223344))
	testing.expect_value(t, signal_peek(devices, 0x0cc), u32(0))
	testing.expect_value(t, queue_status(devices), u32(1) << 16 | 1)

	// Entry 2 runs on its own schedule and overwrites the stored word.
	run_to(&system, QUEUE_FETCH_EDGES - 1 + queue_fill_edges(0))
	testing.expect_value(t, queue_status(devices), u32(2) << 16)
	testing.expect_value(t, u32(signal_read(devices, STORE_ADDRESS)), u32(0x77777777))
	testing.expect_value(t, u32(signal_read(devices, SIGNAL_DRAW + 8)), u32(0x21212121))
	testing.expect_value(t, inspect(&system).fault, cpu.Fault.None)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
