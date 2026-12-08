/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

@(test)
packed_snapshot_replays_unread_operand :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	// NOP, LIT.long 0x12345678 in the upper slot of word zero, HALT.
	image := [?]byte{0x43, 0x33, 0x32, 0x4e, 6, 0, 0, 0, 0x43, 0, 0xfe, 1, 0x78, 0x56, 0x34, 0x12, 0, 0}
	if !testing.expect(t, load_native(&system, image[:])) {
		return
	}
	first := step_native(&system)
	testing.expect_value(t, first.state.native.ir_address, 0)
	testing.expect_value(t, first.state.native.length, 2)
	next := step_native(&system)
	testing.expect_value(t, next.state.native.ir_address, 2)
	testing.expect_value(t, next.state.native.length, 6)
	testing.expect_value(t, next.state.native.operand, 0x12345678)
	testing.expect(t, next.state.native.operand_valid)

	snapshot := make([]byte, snapshot_size(&system))
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect_value(t, write_memory(&system, 4, {0xcd}, 1), Debug_Error.None)
	end, _ := run_clocks(&system, 100)
	testing.expect_value(t, end.state.phase, cpu.Phase.Halted)
	testing.expect_value(t, end.state.native.tos, 0x12345678)

	testing.expect(t, restore_snapshot(&system, snapshot))
	testing.expect_value(t, write_memory(&system, 4, {0xcd}, 1), Debug_Error.None)
	replay, _ := run_clocks(&system, 100)
	testing.expect_value(t, replay, end)
}

@(test)
packed_debugger_ram_write_invalidates_next_slot :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	image := [?]byte{0x43, 0x33, 0x32, 0x4e, 6, 0, 0, 0, 0x43, 0, 0x43, 0, 0, 0}
	if !testing.expect(t, load_native(&system, image[:])) {
		return
	}
	first := step_native(&system)
	testing.expect_value(t, first.state.native.prefetched, 1)
	testing.expect_value(t, write_memory(&system, 2, {0}, 1), Debug_Error.None)
	testing.expect_value(t, inspect(&system).native.prefetched, 0)
	second := step_native(&system)
	testing.expect_value(t, second.state.native.ir_address, 2)
	testing.expect_value(t, second.state.native.ir, 0)

	for legacy in 1 ..= 5 {
		image[4] = byte(legacy)
		testing.expect(t, !load_native(&system, image[:]))
	}
	testing.expect_value(t, inspect(&system), second.state)
}

@(test)
packed_block_restarts_upper_slot_after_timer_irq :: proc(t: ^testing.T) {
	DEST :: 0x5000
	BLOCK_PC :: 18
	ISR :: 24
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	image := [?]byte{
		0x43, 0x33, 0x32, 0x4e, 6, 0, 0, 0,
		1, ISR, 0x38, 0, 0x35, 0, // SETIVEC, EI
		0xfe, 1, 0, 0x50, 0, 0, 1, 0x55, 1, 33, 0x43, 0, // destination, value, count, NOP
		0x41, 0, 0, 0, 0x43, 0, // FILLB, HALT, NOP
		1, 0, 0xfe, 1, 0, 0x20, 0x05, 0xf0, 0x0d, 0, // disable Timer 0
		1, 1, 0xfe, 1, 8, 0xa0, 0x05, 0xf0, 0x0d, 0, // acknowledge Timer 0
		0x37, 0, // IRET
	}
	if !testing.expect(t, load_native(&system, image[:])) {
		return
	}
	start: Run_Result
	for _ in 0 ..< 8 {
		start = step_native(&system)
	}
	testing.expect_value(t, start.state.native.ir_address, BLOCK_PC)
	testing.expect_value(t, start.state.native.tos, 33)
	for address in ([?]u32{IRQ_ENABLE, TIMER0_PERIOD}) {
		reply := cpu.cons32_devices_bus_profile(&system.devices[0], .Write, address, 1, 15, cpu.BUS_PROFILE_V5_1)
		testing.expect(t, reply & cpu.BUS_READY != 0 && reply & (cpu.BUS_ERROR | cpu.BUS_REFUSED) == 0)
	}
	preempted := step_native(&system)
	testing.expect_value(t, preempted.state.native.ir_address, ISR)
	testing.expect_value(t, preempted.state.native.tos, 1)
	saved_npc, valid := peek_ram_word(&system, preempted.state.native.rsp)
	testing.expect(t, valid)
	testing.expect_value(t, saved_npc, BLOCK_PC)
	for index in 0 ..< 32 {
		testing.expect_value(t, system.ram[DEST + index], 0x55)
	}
	testing.expect_value(t, system.ram[DEST + 32], 0)

	resumed: Run_Result
	for _ in 0 ..< 7 {
		resumed = step_native(&system)
	}
	testing.expect_value(t, resumed.state.native.ir_address, BLOCK_PC)
	testing.expect_value(t, resumed.state.native.tos, 1)
	testing.expect_value(t, resumed.state.native.rsp, start.state.native.rsp)
	end, _ := run_clocks(&system, 500)
	testing.expect_value(t, end.state.phase, cpu.Phase.Halted)
	testing.expect_value(t, end.state.native.tos, 0)
	testing.expect_value(t, system.ram[DEST + 32], 0x55)
}

@(test)
packed_block_protects_its_slot_only :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	image := [?]byte{0x43, 0x33, 0x32, 0x4e, 6, 0, 0, 0, 1, 4, 1, 0x55, 1, 1, 0x41, 0, 0, 0}
	testing.expect(t, load_native(&system, image[:]))
	accepted, _ := run_clocks(&system, 300)
	testing.expect_value(t, accepted.state.phase, cpu.Phase.Halted)
	testing.expect_value(t, accepted.state.native.tos, 0)
	testing.expect_value(t, system.ram[4], 0x55)
	image[9] = 6
	testing.expect(t, load_native(&system, image[:]))
	rejected, _ := run_clocks(&system, 300)
	testing.expect_value(t, rejected.state.fault, cpu.Fault.Micro_Trap)
	testing.expect_value(t, rejected.state.instruction >> 45 & 255, 15)
	testing.expect_value(t, rejected.state.native.ir_address, 6)
	testing.expect_value(t, system.ram[6], 0x41)
}

@(test)
packed_long_control_fault_precedes_stack_checks :: proc(t: ^testing.T) {
	CANDIDATE :: cpu.RAM_BYTES - 2
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	for opcode in ([?]u32{0x0f, 0x10}) {
		b: Builder
		install(&b)
		if opcode == 0x10 {
			// Saturate the return stack. A CALL that reached its handler would trap reason 4.
			with(&b, .RDCTX, 5)
			with(&b, .WRCTX, 4)
		}
		// The data stack is empty. A JZ that reached its handler would trap reason 1.
		with(&b, .JMP, CANDIDATE)
		halting_handler(&b)
		image := finish(&b)
		loaded := load_native(&system, image)
		delete(image)
		if !testing.expect(t, loaded) {
			return
		}
		testing.expect_value(t, write_memory(&system, CANDIDATE, {0xfe, opcode}, 1), Debug_Error.None)
		result, _ := run_clocks(&system, 1000)
		expected := initial_frame(12, CANDIDATE)
		expected.npc = CANDIDATE
		expected.fault_address = cpu.RAM_BYTES
		if opcode == 0x10 {
			expected.rs_limit = expected.rs_base
		}
		expect_delivered(t, &system, result.state, expected)
		testing.expect_value(t, result.state.native.fault_pc, CANDIDATE)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
