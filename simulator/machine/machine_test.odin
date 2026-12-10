/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import "cons32:microcode"
import cpu "cons32:simulator/bindings"

// Test images are embedded only under `odin test` so host builds never need them.
when ODIN_TEST {
	MEMORY_IMAGE :: #load("../../build/memory-demo.c32u", []byte)
	PAIRS_IMAGE :: #load("../../build/pairs-demo.c32n", []byte)
} else {
	MEMORY_IMAGE :: []byte{}
	PAIRS_IMAGE :: []byte{}
}

@(test)
boot_and_replay :: proc(t: ^testing.T) {
	first, second: Machine
	if !testing.expect(t, init(&first)) {
		return
	}
	defer destroy(&first)
	if !testing.expect(t, init(&second)) {
		return
	}
	defer destroy(&second)

	initial := inspect(&first)
	testing.expect(t, initial.phase == .Fetch && initial.clocks == 0)
	edge, ok := run_clocks(&first, 1)
	testing.expect(t, ok && edge.clocks == 1 && edge.retired == 0)
	testing.expect(t, edge.state.phase == .Execute && edge.state.a[0] == 0)

	step := step_micro(&first)
	testing.expect(t, step.clocks == 1 && step.retired == 1)
	testing.expect(t, step.state.micro_pc == 1 && step.state.a[0] == 1)
	testing.expect(t, inspect(&second) == initial)

	result, ok_run := run_clocks(&first, MAX_CLOCKS)
	testing.expect(t, ok_run && result.state.phase == .Halted)
	testing.expect(t, result.state.clocks == 9 && result.state.a[2] == 3)
	testing.expect(t, result.state.m[1] == 0x21)
	testing.expect(t, step_micro(&first).clocks == 0)

	_, too_many := run_clocks(&first, MAX_CLOCKS + 1)
	_, none := run_clocks(&first, 0)
	testing.expect(t, !too_many && !none && inspect(&first) == result.state)
	testing.expect(t, reset(&first))
	testing.expect(t, inspect(&first) == initial)
	replay, ok_replay := run_clocks(&first, 9)
	testing.expect(t, ok_replay && replay.state == result.state)
}

@(test)
memory_wait_and_snapshot :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)

	program, parsed := microcode.read_image(MEMORY_IMAGE)
	if !testing.expect(t, parsed && load_program(&system, &program)) {
		return
	}
	waiting, ok := run_clocks(&system, 5)
	testing.expect(t, ok && waiting.state.phase == .Bus_Wait)
	// The request was latched on edge 4 and has sampled one not-ready response on edge 5.
	testing.expect(t, machine_bus_request(waiting.state.bus) == {.Write, 4, 0xFFFFFFFF, 15, 1})
	testing.expect(t, system.ram[4] == 0)

	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect(t, restore_snapshot(&fork, snapshot))
	testing.expect(t, inspect(&fork) == waiting.state)

	expected, _ := run_clocks(&system, MAX_CLOCKS)
	actual, _ := run_clocks(&fork, MAX_CLOCKS)
	testing.expect(t, expected == actual && actual.state.phase == .Halted)
	testing.expect(t, actual.state.a[2] == 0xFFFF01FF)

	snapshot[4] = 2 // A v2 header.
	testing.expect(t, !restore_snapshot(&fork, snapshot))
	snapshot[4] = 1
	testing.expect(t, !restore_snapshot(&fork, snapshot))
	testing.expect(t, inspect(&fork) == actual.state)

	// Restore is atomic: a CPU block the C side rejects must leave the target and its RAM alone.
	snapshot[SNAPSHOT_CPU_START] = 0xff // Phase word 0 is out of range.
	ram_index := SNAPSHOT_CPU_END + 100
	original_byte := fork.ram[100]
	snapshot[ram_index] = original_byte ~ 0xff
	testing.expect(t, !restore_snapshot(&fork, snapshot))
	testing.expect(t, inspect(&fork) == actual.state)
	testing.expect(t, fork.ram[100] == original_byte)

	testing.expect(t, !restore_snapshot(&fork, snapshot[:len(snapshot) - 1]))
	long := make([]byte, SNAPSHOT_SIZE + 1)
	defer delete(long)
	testing.expect(t, !restore_snapshot(&fork, long))
	testing.expect(t, inspect(&fork) == actual.state)
}

@(test)
scratch_and_native_tos :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system) && reset(&system)) {
		return
	}
	defer destroy(&system)
	_, _ = run_clocks(&system, MAX_CLOCKS)

	buffer: [64]u32
	view, ok := read_scratch(&system, .M, 0, 2, buffer[:])
	testing.expect(t, ok && len(view) == 2 && view[1] == 0x21)
	_, bad_bank := read_scratch(&system, .M, 15, 2, buffer[:])
	_, too_many := read_scratch(&system, .A, 0, 65, buffer[:])
	_, short := read_scratch(&system, .A, 0, 2, buffer[:1])
	_, zero := read_scratch(&system, .A, 0, 0, buffer[:])
	testing.expect(t, !bad_bank && !too_many && !short && !zero)
	view, ok = read_scratch(&system, .A, 250, 6, buffer[:])
	testing.expect(t, ok && len(view) == 6)

	_, has_tos := native_tos(&system)
	testing.expect(t, !has_tos) // dsp 0 is not below ds_base 0
}

@(test)
native_pairs :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	testing.expect(t, load_native(&system, PAIRS_IMAGE))
	result, ok := run_clocks(&system, MAX_CLOCKS)
	for ok && result.state.phase != .Halted && result.state.phase != .Faulted {
		result, ok = run_clocks(&system, MAX_CLOCKS)
	}
	state := result.state
	testing.expect(t, state.native.npc == 0x4A && state.native.dsp == 0x00EFFFFC)
	testing.expect(t, state.native.rsp == 0x01000000 && state.a[3] == 0x100008)
	tos, has_tos := native_tos(&system)
	testing.expect(t, has_tos && tos == 0x2A)
}

// A microprogram sets IE from ONE (M-space destination 26), then spins. Timer 0 reloads at 3,
// so with the device tick after the CPU on each edge its expiry is set on edge 3: remaining
// 3 -> 2 on edge 1, 2 -> 1 on edge 2, expiry on edge 3. PENDING is therefore set after edge 3,
// and the level computed after that tick reaches the CPU before edge 4 (spec/devices/mmio-v2.md,
// the CPU line). The IRQ sample reads the level the last edge ran with, so it is still 0 after
// edge 3 and 1 after edge 4.
@(test)
irq_reaches_cpu :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	program := microcode.empty_program()
	set_ie := microcode.Micro{alu = .PASS_M, m = .ONE, dest_kind = .M_SPACE, dest = u8(microcode.Dest_M.IE)}
	program.control[0] = microcode.encode(set_ie)
	program.control[1] = microcode.encode({seq = .JMP, target = 1})
	if !testing.expect(t, load_program(&system, &program)) {
		return
	}
	devices := &system.devices[0]
	testing.expect(t, cpu.cons32_devices_bus(devices, .Write, 0xF0052000, 3, 15) & cpu.BUS_READY != 0)
	testing.expect(t, cpu.cons32_devices_bus(devices, .Write, 0xF005A004, 1, 15) & cpu.BUS_READY != 0)

	signal :: proc(system: ^Machine, which: cpu.Signal) -> u64 {
		return cpu.cons32_cpu_observe(system.cpu_state, which)
	}
	before, _ := run_clocks(&system, 2)
	testing.expect_value(t, before.state.clocks, 2)
	testing.expect_value(t, read_register(&system, IRQ_PENDING_INDEX), 0)
	testing.expect_value(t, signal(&system, .IE), 1)
	testing.expect_value(t, signal(&system, .IRQ), 0)

	_, _ = run_clocks(&system, 1) // Edge 3: the expiry sets PENDING in this edge's device tick.
	testing.expect_value(t, read_register(&system, IRQ_PENDING_INDEX), 1)
	testing.expect_value(t, cpu.cons32_devices_irq(devices), 1)
	testing.expect_value(t, signal(&system, .IRQ), 0)

	_, _ = run_clocks(&system, 1) // Edge 4 runs with the level raised on edge 3.
	testing.expect_value(t, signal(&system, .IRQ), 1)

	// Disabling between edges lowers the level the next edge runs with.
	testing.expect(t, cpu.cons32_devices_bus(devices, .Write, 0xF005A004, 0, 15) & cpu.BUS_READY != 0)
	_, _ = run_clocks(&system, 1)
	testing.expect_value(t, signal(&system, .IRQ), 0)
}

// The guest itself writes ENABLE = 0. The level an edge runs with is fixed before that edge's bus
// access, so the CPU line stays high on the edge E of the write (the interrupt was raised earlier
// and may still be taken) and falls on edge E + 1. PENDING stays set. Timer 0 (reload 3) expires on
// edge 3, long before the store. The program builds A0 = F005A004 with eight deposits of ones
// (F0000000 plus bits 18, 16, 15, 13 and 2) and stores zero there.
@(test)
guest_enable_write_lowers_level_next_edge :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	program := microcode.empty_program()
	program.control[0] = microcode.encode({
		alu = .NOT, a = 1, m = .ZERO, dest_kind = .M_SPACE, dest = u8(microcode.Dest_M.M0),
	})
	positions := [?]u8{28, 18, 16, 15, 13, 2}
	for position, index in positions {
		program.control[1 + index] = microcode.encode({
			alu = .DEPOSIT, a = 0, m = .M0, dest_kind = .A, dest = 0,
			position = position, width = 4 if position == 28 else 1,
		})
	}
	program.control[7] = microcode.encode({alu = .PASS_L, a = 0, m = .ZERO, mem = .STORE})
	program.control[8] = microcode.encode({seq = .JMP, target = 8})
	if !testing.expect(t, load_program(&system, &program)) {
		return
	}
	devices := &system.devices[0]
	testing.expect(t, cpu.cons32_devices_bus(devices, .Write, 0xF0052000, 3, 15) & cpu.BUS_READY != 0)
	testing.expect(t, cpu.cons32_devices_bus(devices, .Write, 0xF005A004, 1, 15) & cpu.BUS_READY != 0)

	irq :: proc(system: ^Machine) -> u64 {
		return cpu.cons32_cpu_observe(system.cpu_state, .IRQ)
	}
	write_edge := 0
	for edge in 1 ..= 80 {
		_, _ = run_clocks(&system, 1)
		if read_register(&system, IRQ_ENABLE_INDEX) == 0 {
			write_edge = edge
			break
		}
	}
	if !testing.expect(t, write_edge > 3) {
		return
	}
	testing.expect_value(t, read_register(&system, IRQ_PENDING_INDEX) & 1, 1)
	testing.expect_value(t, irq(&system), 1) // Edge E ran with the level raised earlier.
	_, _ = run_clocks(&system, 1)
	testing.expect_value(t, irq(&system), 0) // Edge E + 1 sees ENABLE clear.
}

machine_bus_request :: proc(report: Bus_Report) -> Bus_Request {
	return {report.command, report.address, report.data, report.lanes, report.waited}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
