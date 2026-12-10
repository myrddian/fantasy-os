/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

@(private)
wait_program :: proc(upper_resume: bool) -> (image: []byte, resume_pc: u32) {
	b: Builder
	branch(&b, .LIT, "handler")
	op(&b, .SETIVEC, .EI)
	if upper_resume {
		op(&b, .NOP)
	}
	op(&b, .WAITIRQ)
	resume_pc = builder_pc(&b)
	lit(&b, 0x51)
	op(&b, .HALT)
	mark(&b, "handler")
	with(&b, .RDCTX, 1)
	op(&b, .LOAD)
	record(&b, 1)
	lit(&b, 0)
	lit(&b, IRQ_ENABLE)
	op(&b, .STORE, .IRET)
	return finish(&b), resume_pc
}

@(private)
enter_interrupt_wait :: proc(t: ^testing.T, system: ^Machine, image: []byte) -> bool {
	if !testing.expect(t, load_native(system, image)) {
		return false
	}
	for _ in 0..<128 {
		event := clock_edge(system, nil)
		if cpu.cons32_cpu_observe(system.cpu_state, .Phase) == u64(cpu.Phase.Interrupt_Wait) {
			return testing.expect_value(t, event, cpu.Event.Retired)
		}
	}
	return testing.expect(t, false, "WAITIRQ did not park")
}

@(private = "file")
expect_wait_state :: proc(t: ^testing.T, state: State, resume_pc: u32) {
	testing.expect_value(t, state.phase, cpu.Phase.Interrupt_Wait)
	testing.expect_value(t, state.native.npc, resume_pc)
	testing.expect_value(t, state.native.ir, 0x45)
	testing.expect_value(t, state.native.prefetched, 0)
	testing.expect_value(t, state.bus.command, cpu.Bus_Command.Idle)
	testing.expect(t, state.native.ie && !state.native.operand_valid)
}

@(private = "file")
match_edges :: proc(t: ^testing.T, scalar, batch: ^Machine, clocks: u32) -> Run_Result {
	expected := scalar_budget(scalar, clocks)
	actual := run(batch, clocks, false)
	testing.expect_value(t, actual, expected)
	return actual
}

@(private)
expect_same_snapshot :: proc(t: ^testing.T, scalar, batch: ^Machine, a: []byte) {
	b := make([]byte, len(a))
	defer delete(b)
	if testing.expect(t, save_snapshot(scalar, a) && save_snapshot(batch, b)) {
		testing.expect(t, string(a) == string(b))
	}
}

@(test)
interrupt_wait_timer_replays_before_and_after_expiry :: proc(t: ^testing.T) {
	PERIOD :: 12001
	scalar, batch: Machine
	if !testing.expect(t, init(&scalar)) {
		return
	}
	defer destroy(&scalar)
	if !testing.expect(t, init(&batch)) {
		return
	}
	defer destroy(&batch)
	image, resume_pc := wait_program(true)
	defer delete(image)
	if !enter_interrupt_wait(t, &scalar, image) {
		return
	}
	parked := inspect(&scalar)
	expect_wait_state(t, parked, resume_pc)
	testing.expect_value(t, resume_pc & 3, 2)
	devices := &scalar.devices[0]
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, TIMER0_PERIOD, PERIOD, 15), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, IRQ_ENABLE, 1, 15), cpu.BUS_READY)

	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	if !testing.expect(t, save_snapshot(&scalar, snapshot) && restore_snapshot(&batch, snapshot)) {
		return
	}
	before := match_edges(t, &scalar, &batch, PERIOD - 1)
	expect_wait_state(t, before.state, resume_pc)
	testing.expect_value(t, before.retired, 0)
	testing.expect_value(t, read_register(&batch, IRQ_PENDING_INDEX) & 1, 0)
	expiry := match_edges(t, &scalar, &batch, 1)
	expect_wait_state(t, expiry.state, resume_pc)
	testing.expect_value(t, expiry.state.clocks, parked.clocks + PERIOD)
	testing.expect_value(t, read_register(&batch, IRQ_PENDING_INDEX) & 1, 1)
	testing.expect_value(t, observe(batch.cpu_state, .IRQ), 0)
	expect_same_snapshot(t, &scalar, &batch, snapshot)
	if !testing.expect(t, restore_snapshot(&batch, snapshot)) {
		return
	}
	woke := match_edges(t, &scalar, &batch, 1)
	testing.expect_value(t, woke.state.clocks, parked.clocks + PERIOD + 1)
	testing.expect_value(t, woke.state.phase, cpu.Phase.Execute)
	testing.expect_value(t, woke.state.micro_pc, 6)
	testing.expect_value(t, woke.retired, 0)
	testing.expect_value(t, woke.state.native.dispatches, parked.native.dispatches)
	testing.expect(t, !woke.state.native.ie)
	finished := match_edges(t, &scalar, &batch, 2000)
	testing.expect_value(t, finished.state.phase, cpu.Phase.Halted)
	testing.expect_value(t, finished.state.native.tos, 0x51)
	expect_ram(t, &batch, RESULTS, {resume_pc})
	expect_same_snapshot(t, &scalar, &batch, snapshot)
}

@(test)
interrupt_wait_wakes_on_already_sampled_irq :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	image, resume_pc := wait_program(false)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	admitted := step_native(&system)
	for _ in 0..<5 {
		if admitted.state.native.ir == 0x45 {
			break
		}
		admitted = step_native(&system)
	}
	testing.expect_value(t, admitted.state.native.ir, 0x45)
	cpu.cons32_cpu_set_irq(system.cpu_state, 1)
	testing.expect_value(t, cpu.cons32_cpu_tick_bus(system.cpu_state, cpu.BUS_READY), cpu.Event.Retired)
	expect_wait_state(t, inspect(&system), resume_pc)
	testing.expect_value(t, cpu.cons32_cpu_tick_bus(system.cpu_state, 0), cpu.Event.Advanced)
	woke := inspect(&system)
	testing.expect_value(t, woke.micro_pc, 6)
	testing.expect_value(t, woke.clocks, admitted.state.clocks + 2)
	testing.expect_value(t, woke.native.dispatches, admitted.state.native.dispatches)
}

@(test)
interrupt_wait_vblank_and_host_input_edges :: proc(t: ^testing.T) {
	scalar, batch: Machine
	if !testing.expect(t, init(&scalar)) {
		return
	}
	defer destroy(&scalar)
	if !testing.expect(t, init(&batch)) {
		return
	}
	defer destroy(&batch)
	image, resume_pc := wait_program(false)
	defer delete(image)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	for mask in ([?]u32{1 << 6, 1 << 2}) {
		cpu.cons32_devices_reset(&scalar.devices[0], scalar.ram_bytes)
		if !enter_interrupt_wait(t, &scalar, image) {
			return
		}
		devices := &scalar.devices[0]
		parked := inspect(&scalar)
		testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, IRQ_ENABLE, mask, 15), cpu.BUS_READY)
		expiry: u32 = 1
		if mask == 1 << 6 {
			// The first blank after reset is edge 266,667.
			expiry = 266_667 - u32(parked.clocks)
		} else {
			testing.expect_value(t, cpu.cons32_input_push(devices, 0x07000061), 1)
		}
		if !testing.expect(t, save_snapshot(&scalar, snapshot) && restore_snapshot(&batch, snapshot)) {
			return
		}
		before := scalar_budget(&scalar, expiry - 1)
		testing.expect_value(t, read_register(&scalar, IRQ_PENDING_INDEX) & mask, 0)
		at_event := scalar_budget(&scalar, 1)
		expect_wait_state(t, at_event.state, resume_pc)
		testing.expect_value(t, read_register(&scalar, IRQ_PENDING_INDEX) & mask, mask)
		woke := scalar_budget(&scalar, 1)
		testing.expect_value(t, woke.state.clocks, parked.clocks + u64(expiry) + 1)
		testing.expect_value(t, woke.state.micro_pc, 6)
		batched := run(&batch, expiry + 1, false)
		testing.expect_value(t, batched, Run_Result{before.clocks + 2, 0, woke.state})
		expect_same_snapshot(t, &scalar, &batch, snapshot)
	}
}

@(test)
interrupt_wait_clock_wrap :: proc(t: ^testing.T) {
	scalar, batch: Machine
	if !testing.expect(t, init(&scalar)) {
		return
	}
	defer destroy(&scalar)
	if !testing.expect(t, init(&batch)) {
		return
	}
	defer destroy(&batch)
	image, resume_pc := wait_program(false)
	defer delete(image)
	if !enter_interrupt_wait(t, &scalar, image) {
		return
	}
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&scalar, snapshot))
	clock :: SNAPSHOT_CPU_START + 8 * 9
	endian.put_u64(snapshot[clock:][:8], .Little, max(u64) - 3)
	if testing.expect(t, restore_snapshot(&scalar, snapshot) && restore_snapshot(&batch, snapshot)) {
		result := match_edges(t, &scalar, &batch, 10)
		expect_wait_state(t, result.state, resume_pc)
		testing.expect_value(t, result.state.clocks, 6)
		expect_same_snapshot(t, &scalar, &batch, snapshot)
	}
}

@(test)
interrupt_wait_masked_falls_through :: proc(t: ^testing.T) {
	b: Builder
	op(&b, .DI, .WAITIRQ)
	lit(&b, 0x51)
	op(&b, .HALT)
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect_value(t, state.native.tos, 0x51)
	testing.expect_value(t, state.native.dispatches, 4)
}

@(test)
interrupt_wait_snapshot_version_and_validation :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	// A v12 file has the device payload without the 81,920-byte glyph plane and the 512-byte
	// region table.
	v12 := legacy_snapshot_fixture(snapshot, 12, 40_209_280)
	defer delete(v12)
	testing.expect(t, restore_snapshot(&system, v12), "v12 boot snapshots are still valid")

	image, _ := wait_program(false)
	defer delete(image)
	if !enter_interrupt_wait(t, &system, image) {
		return
	}
	testing.expect(t, save_snapshot(&system, snapshot))
	before := inspect(&system)
	// The boot-time v12 file with only its CPU block replaced by the waiting CPU's, so the refusal
	// isolates the phase rule.
	block := 8 * V15_CPU_WORDS
	copy(v12[LEGACY_CPU_START:][:block], snapshot[SNAPSHOT_CPU_START:][:block])
	testing.expect(t, !restore_snapshot(&system, v12), "v12 cannot encode an interrupt wait")
	ie := SNAPSHOT_CPU_START + 8 * 37
	endian.put_u64(snapshot[ie:][:8], .Little, 0)
	testing.expect(t, !restore_snapshot(&system, snapshot), "a parked CPU must have IE set")
	testing.expect_value(t, inspect(&system), before)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
