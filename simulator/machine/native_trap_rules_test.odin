/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// SETTVEC and the delivery rules of native ISA v3 that one trap per reason does not show:
// stacks, interrupts and the busy frame (spec/isa/native-v3.md).

@(private = "file")
run_with_trap :: proc(t: ^testing.T, system: ^Machine, b: ^Builder) -> State {

	return run_native(t, system, finish(b))
}

// SETTVEC pops the handler, then the frame, into A19 and A18. FAULT_VECTOR follows the handler.
@(test)
settvec_sets_vector :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	set: Builder
	lit(&set, FRAME)
	lit(&set, 0x1234)
	op(&set, .SETTVEC, .HALT)
	state := run_with_trap(t, &system, &set)
	testing.expect_value(t, trap_vector(&system), [2]u32{FRAME, 0x1234})
	testing.expect_value(t, state.native.dsp, 0x00F00000)
	testing.expect(t, state.native.fault_vector)

	cleared: Builder
	lit(&cleared, FRAME)
	lit(&cleared, 0x1234)
	op(&cleared, .SETTVEC)
	lit(&cleared, 0x5678)
	lit(&cleared, 0)
	op(&cleared, .SETTVEC, .HALT)
	state = run_with_trap(t, &system, &cleared)
	testing.expect_value(t, trap_vector(&system), [2]u32{0x5678, 0})
	testing.expect(t, !state.native.fault_vector)

	// One entry enters vector 1 before either register changes, and with no handler it halts.
	short: Builder
	lit(&short, 0x1234)
	op(&short, .SETTVEC)
	state = run_with_trap(t, &system, &short)
	testing.expect_value(t, state.fault, cpu.Fault.Micro_Trap)
	testing.expect_value(t, state.instruction >> 45 & 255, 1)
	testing.expect_value(t, trap_vector(&system), [2]u32{0, 0})

}

// A push at DS_LIMIT delivers, and the handler pushes on the trap stack, not the full one. The
// trapped stack's entries were on chip only, and delivery spilled them to their homes.
@(test)
trap_stack_overflow_delivers :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	install(&b)
	body_overflow(&b)
	halting_handler(&b)
	state := run_with_trap(t, &system, &b)
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	expect_ram(t, &system, FRAME + 16, {0x00EFFFF8})
	expect_ram(t, &system, FRAME + 28, {0x00EFFFF8})
	expect_ram(t, &system, 0x00EFFFF8, {2, 1})
	testing.expect_value(t, state.native.dsp, TRAP_DS_BASE - 4)
}

@(test)
trap_spills_buffer :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	install(&b)
	for value in ([?]u32{7, 5, 3, 0}) {
		lit(&b, value)
	}
	op(&b, .DIV)
	halting_handler(&b)
	state := run_with_trap(t, &system, &b)
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	expect_ram(t, &system, FRAME + 4, {9})
	expect_ram(t, &system, FRAME + 16, {0x00EFFFF0})
	expect_ram(t, &system, 0x00EFFFF0, {0, 3, 5, 7})
}

// A trap in a vector 6 handler records IE = 0, which hardware cleared on entry, and the RSP
// below the pushed return address.
@(test)
trap_in_interrupt_handler :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	install(&b)
	branch(&b, .LIT, "interrupt")
	op(&b, .SETIVEC)
	poke(&b, 1, TIMER0_PERIOD)
	poke(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	mark(&b, "spin")
	branch(&b, .JMP, "spin")
	mark(&b, "interrupt")
	mark(&b, "trap")
	with(&b, .RDCTX, 19)
	halting_handler(&b)
	pc := b.labels["trap"]
	state := run_with_trap(t, &system, &b)
	expected := initial_frame(11, pc)
	expected.npc = pc + 6
	expected.rsp = 0x00FFFFFC
	expect_delivered(t, &system, state, expected)
}

// A trap before the handler frees the frame halts with its own reason, and the frame keeps the
// first trap. Once the handler clears STATUS, the next trap delivers again.
@(test)
double_fault_halts :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	busy: Builder
	install(&busy)
	body_divide(&busy)
	mark(&busy, "handler")
	op(&busy, .DROP)
	pc := busy.labels["trap"]
	state := run_with_trap(t, &system, &busy)
	testing.expect_value(t, state.fault, cpu.Fault.Micro_Trap)
	testing.expect_value(t, state.instruction >> 45 & 255, 1)
	expect_ram(t, &system, FRAME, {1, 9, pc, pc + 2, 0x00EFFFF8})
	testing.expect(t, state.native.fault_vector)

	// The handler counts its runs at COUNTER: the first frees the frame and traps again.
	freed: Builder
	install(&freed)
	body_divide(&freed)
	mark(&freed, "handler")
	lit(&freed, COUNTER)
	op(&freed, .LOAD)
	branch(&freed, .JZ, "first")
	op(&freed, .HALT)
	mark(&freed, "first")
	poke(&freed, 1, COUNTER)
	poke(&freed, 0, FRAME)
	mark(&freed, "second")
	op(&freed, .DROP)
	second := freed.labels["second"]
	state = run_with_trap(t, &system, &freed)
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	expect_ram(t, &system, FRAME, {1, 1, second, second + 2, TRAP_DS_BASE, TRAP_RS_BASE})
}

// A bus error on the frame stops the machine with Memory_Error instead of entering vector 7
// again, since delivery clears FAULT_VECTOR until it reaches the handler.
@(test)
trap_bad_frame_faults :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 0x01000000)
	lit(&b, 0x100)
	op(&b, .SETTVEC)
	body_divide(&b)
	state := run_with_trap(t, &system, &b)
	testing.expect_value(t, state.fault, cpu.Fault.Memory_Error)
	testing.expect_value(t, state.native.fault_address, 0)
	testing.expect(t, !state.native.fault_vector)
}

// Delivery empties the micro-return stack, so traps inside DIV's and DIVU's microcode
// subroutines leave no CALL entries. The handler frees the frame and divides by zero again,
// alternating DIVU and DIV, until it has taken 200 traps.
@(test)
repeated_divide_traps :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	install(&b)
	body_divide(&b)
	mark(&b, "handler")
	lit(&b, COUNTER)
	op(&b, .LOAD)
	lit(&b, 1)
	op(&b, .ADD, .DUP)
	lit(&b, COUNTER)
	op(&b, .STORE)
	poke(&b, 0, FRAME)
	op(&b, .DUP)
	lit(&b, 200)
	op(&b, .EQ)
	branch(&b, .JZ, "again")
	op(&b, .HALT)
	mark(&b, "again")
	lit(&b, 1)
	op(&b, .AND)
	branch(&b, .JZ, "signed")
	lit(&b, 5)
	lit(&b, 0)
	op(&b, .DIVU)
	mark(&b, "signed")
	lit(&b, 5)
	lit(&b, 0)
	op(&b, .DIV)
	state := run_with_trap(t, &system, &b)
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	expect_ram(t, &system, COUNTER, {200})
	expect_ram(t, &system, FRAME + 4, {9})
	testing.expect_value(t, state.return_depth, 0)
}

// v2's "operands stay" holds for ROT in the v3 image, delivered or halted: on one or two entries
// its depth check traps with reason 1 and the entries remain, on chip or spilled by delivery.
@(test)
rot_operands_stay :: proc(t: ^testing.T) {
	for depth in 1..=2 {
		system: Machine
		if !testing.expect(t, init(&system)) {
			return
		}
		b: Builder
		install(&b)
		for value in 1..=depth {
			lit(&b, u32(value) * 0x11)
		}
		op(&b, .ROT)
		halting_handler(&b)
		state := run_with_trap(t, &system, &b)
		dsp := 0x00F00000 - 4 * u32(depth)
		testing.expect_value(t, state.phase, cpu.Phase.Halted)
		expect_ram(t, &system, FRAME + 4, {1})
		expect_ram(t, &system, FRAME + 16, {dsp})
		expect_ram(t, &system, dsp, {0x22, 0x11} if depth == 2 else {0x11})

		halted: Builder
		for value in 1..=depth {
			lit(&halted, u32(value) * 0x11)
		}
		op(&halted, .ROT)
		state = run_native(t, &system, finish(&halted))
		testing.expect_value(t, state.instruction >> 45 & 255, 1)
		testing.expect_value(t, state.native.dsp, dsp)
		testing.expect_value(t, state.native.buffered, u32(depth))
		testing.expect_value(t, state.native.tos, u32(depth) * 0x11)
		destroy(&system)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
