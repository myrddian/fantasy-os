/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import "cons32:microcode"
import cpu "cons32:simulator/bindings"

@(private)
scalar_budget :: proc(machine: ^Machine, limit: u32) -> Run_Result {
	result: Run_Result
	for _ in 0..<limit {
		event := clock_edge(machine, nil)
		if event == .Idle {
			break
		}
		result.clocks += 1
		if event == .Retired {
			result.retired += 1
		}
		if event == .Trapped {
			break
		}
	}
	result.state = inspect(machine)
	return result
}

@(test)
batched_clock_matches_scalar_io_and_deadlines :: proc(t: ^testing.T) {
	DISK_COMMAND :: 0xf0054208
	scalar, batched: Machine
	if !testing.expect(t, init(&scalar)) {
		return
	}
	defer destroy(&scalar)
	if !testing.expect(t, init(&batched)) {
		return
	}
	defer destroy(&batched)

	builder: Builder
	mark(&builder, "poll")
	for address in ([?]u32{cpu.VIDEO_BASE + 8, 0xf005b120, 0xf0200000, TIMER0_PERIOD + 4}) {
		lit(&builder, address)
		op(&builder, .LOAD, .DROP)
	}
	// ACK while key and mail levels remain asserted, then leave a quiet span between polls.
	lit(&builder, 0x14)
	lit(&builder, IRQ_ENABLE + 4)
	op(&builder, .STORE)
	lit(&builder, 211)
	mark(&builder, "delay")
	lit(&builder, 1)
	op(&builder, .SUB, .DUP)
	branch(&builder, .JZ, "done")
	branch(&builder, .JMP, "delay")
	mark(&builder, "done")
	op(&builder, .DROP)
	branch(&builder, .JMP, "poll")
	image := finish(&builder)
	defer delete(image)
	for system in ([?]^Machine{&scalar, &batched}) {
		if !testing.expect(t, load_native(system, image)) {
			return
		}
		devices := &system.devices[0]
		for write in ([?][2]u32{
			{IRQ_ENABLE, 0x7f}, {TIMER0_PERIOD, 362}, {DISK_COMMAND, 1}, {cpu.VIDEO_BASE + 4, 1},
		}) {
			testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, write[0], write[1], 15), cpu.BUS_READY)
		}
		testing.expect_value(t, cpu.cons32_input_push(devices, 0x07000061), 1)
		testing.expect_value(t, cpu.cons32_mail_send(devices, 123), 1)
	}

	for budget in ([?]u32{0, 1, 361, 1, 32, 4096, 262_166, 256, 533_400}) {
		expected := scalar_budget(&scalar, budget)
		actual := run(&batched, budget, false)
		testing.expect_value(t, actual, expected)
	}
	scalar_cpu, batched_cpu: [cpu.CPU_SNAPSHOT_WORDS]u64
	cpu.cons32_cpu_save(scalar.cpu_state, &scalar_cpu[0])
	cpu.cons32_cpu_save(batched.cpu_state, &batched_cpu[0])
	testing.expect(t, scalar_cpu == batched_cpu)
	testing.expect(t, string(scalar.ram) == string(batched.ram))
	testing.expect(t, string(scalar.devices) == string(batched.devices))
}

@(test)
batched_terminal_stop_preserves_the_last_irq_sample :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	for halt in ([?]struct {budget: u32, stop: bool, event: cpu.Event}{
		{9, false, .Retired},
		{10, true, .Retired},
		{10, false, .Idle},
	}) {
		testing.expect(t, reset(&system))
		clocks, _, event := batch_edges(&system, halt.budget, halt.stop)
		testing.expect(t, event == halt.event && clocks == 9)
		testing.expect_value(t, inspect(&system).phase, cpu.Phase.Halted)
	}
	devices := &system.devices[0]
	reply := cpu.cons32_devices_bus(devices, .Write, IRQ_ENABLE, 0x10, 15)
	testing.expect_value(t, reply, cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_mail_send(devices, 123), 1)
	cpu.cons32_devices_tick(devices)
	testing.expect_value(t, cpu.cons32_devices_irq(devices), 1)
	testing.expect_value(t, observe(system.cpu_state, .IRQ), 0)

	clocks, retired, stopped := batch_edges(&system, 1, true)
	testing.expect(t, clocks == 0 && retired == 0 && stopped == .Idle)
	testing.expect_value(t, observe(system.cpu_state, .IRQ), 0)
	clocks, retired, stopped = batch_edges(&system, 1)
	testing.expect(t, clocks == 0 && retired == 0 && stopped == .Idle)
	testing.expect_value(t, observe(system.cpu_state, .IRQ), 0)

	vblank := cpu.cons32_machine_vblank_clocks(devices, 1)
	report := cpu.Machine_Bus_Report{command = .Write, address = 0xff}
	stepped := cpu.cons32_machine_step(
		system.cpu_state, &system.ram[0], &system.rom[0], system.ram_bytes, devices, &report,
	)
	testing.expect(t, stepped == .Idle && report == cpu.Machine_Bus_Report{})
	testing.expect_value(t, observe(system.cpu_state, .IRQ), 0)
	testing.expect_value(t, cpu.cons32_machine_vblank_clocks(devices, 1), vblank)
}

@(test)
machine_step_reports_only_bus_presentations :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	program, parsed := microcode.read_image(MEMORY_IMAGE)
	if !testing.expect(t, parsed && load_program(&system, &program)) {
		return
	}
	// Edge 4 issues a RAM write. Edges 5 and 6 present it to memory.
	run(&system, 3, false)
	for expected in ([?]cpu.Machine_Bus_Report{
		{},
		{.Write, 4, 0xffff_ffff, 15, 0, 1, 0, 0},
		{.Write, 4, 0xffff_ffff, 15, 1, 1, 0, u32(cpu.BUS_READY >> 32)},
	}) {
		report: cpu.Machine_Bus_Report
		stepped := cpu.cons32_machine_step(
			system.cpu_state, &system.ram[0], &system.rom[0], system.ram_bytes, &system.devices[0], &report,
		)
		testing.expect_value(t, report, expected)
		if expected.reply_high == 0 {
			testing.expect_value(t, stepped, cpu.Event.Advanced)
			testing.expect_value(t, system.ram[4], 0)
		} else {
			testing.expect_value(t, stepped, cpu.Event.Retired)
			testing.expect_value(t, system.ram[4], 0xff)
		}
	}
}

@(test)
terminal_fault_retires_the_device_edge :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	// The reset fill is edge 1. Both TRAP and timer expiry occur on edge 2.
	program := microcode.empty_program()
	program.control[0] = microcode.encode({seq = .TRAP, target = 1})
	for batched in ([?]bool{false, true}) {
		if !testing.expect(t, reset(&system) && load_program(&system, &program)) {
			return
		}
		devices := &system.devices[0]
		testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, TIMER0_PERIOD, 2, 15), cpu.BUS_READY)
		testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, IRQ_ENABLE, 1, 15), cpu.BUS_READY)
		if batched {
			clocks, retired, event := batch_edges(&system, 4)
			testing.expect(t, event == .Trapped && clocks == 2 && retired == 0)
		} else {
			testing.expect_value(t, clock_edge(&system, nil), cpu.Event.Advanced)
			testing.expect_value(t, clock_edge(&system, nil), cpu.Event.Trapped)
		}
		state := inspect(&system)
		testing.expect(t, state.phase == .Faulted && state.fault == .Micro_Trap && state.clocks == 2)
		testing.expect_value(t, cpu.cons32_devices_irq(devices), 1)
		testing.expect_value(t, observe(system.cpu_state, .IRQ), 0)
		vblank := cpu.cons32_machine_vblank_clocks(devices, 1)
		clocks, retired, event := batch_edges(&system, 4)
		testing.expect(t, event == .Idle && clocks == 0 && retired == 0)
		testing.expect_value(t, clock_edge(&system, nil), cpu.Event.Idle)
		testing.expect_value(t, cpu.cons32_machine_vblank_clocks(devices, 1), vblank)
		testing.expect_value(t, observe(system.cpu_state, .IRQ), 0)
	}
}

@(test)
machine_step_reports_profiled_device_refusal :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	devices := &system.devices[0]
	// A read from the write-only ACK is ERROR in the legacy device-only API.
	legacy := cpu.cons32_devices_bus(devices, .Read, IRQ_ACK, 0, 15)
	testing.expect_value(t, legacy, cpu.BUS_READY | cpu.BUS_ERROR)

	builder: Builder
	lit(&builder, IRQ_ACK)
	op(&builder, .LOAD, .HALT)
	image := finish(&builder)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	for _ in 0..<MAX_CLOCKS_PER_MICROINSTRUCTION {
		report: cpu.Machine_Bus_Report
		event := cpu.cons32_machine_step(
			system.cpu_state, &system.ram[0], &system.rom[0], system.ram_bytes, devices, &report,
		)
		if report.address == IRQ_ACK && report.command == .Read {
			testing.expect_value(t, report.source, 1)
			reply := u64(report.reply_high) << 32 | u64(report.reply_low)
			direction_refusal := u64(1) << cpu.BUS_REFUSAL_SHIFT
			testing.expect_value(t, reply, cpu.BUS_READY | cpu.BUS_REFUSED | direction_refusal | 0xffff_ffff)
			return
		}
		if event == .Idle || event == .Trapped {
			break
		}
	}
	testing.expect(t, false, "the machine did not present the ACK read")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
