/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "cons32:microcode"
import "core:testing"
import cpu "cons32:simulator/bindings"

// Trap delivery of native ISA v3 (spec/isa/native-v3.md#trap-delivery). A test installs the
// trap frame at FRAME with the kernel trap stack below it, and its handler pushes one word and
// halts. Each trapping body marks its trapping opcode "trap".

FRAME :: 0x00004000
TRAP_DS_LIMIT :: 0x00080000
TRAP_DS_BASE :: 0x00081000
TRAP_RS_LIMIT :: 0x00082000
TRAP_RS_BASE :: 0x00083000
HANDLER_MARK :: 0x4B1D

poke :: proc(b: ^Builder, value, address: u32) {
	lit(b, value)
	lit(b, address)
	op(b, .STORE)
}

// Writes the kernel trap stack into the frame and installs it with the handler at "handler".
install :: proc(b: ^Builder) {
	poke(b, TRAP_DS_LIMIT, FRAME + 52)
	poke(b, TRAP_DS_BASE, FRAME + 56)
	poke(b, TRAP_DS_BASE, FRAME + 60)
	poke(b, TRAP_RS_LIMIT, FRAME + 64)
	poke(b, TRAP_RS_BASE, FRAME + 68)
	poke(b, TRAP_RS_BASE, FRAME + 72)
	lit(b, FRAME)
	branch(b, .LIT, "handler")
	op(b, .SETTVEC)
}

halting_handler :: proc(b: ^Builder) {
	mark(b, "handler")
	lit(b, HANDLER_MARK)
	op(b, .HALT)
}

// Saved words at frame offsets 4-48, and the frame of a trap on the v2 initial stacks.
Frame :: struct {
	reason, pc, npc, dsp, rsp, fp, ds_limit, ds_base, rs_limit, rs_base, ie, fault_address: u32,
}

initial_frame :: proc(reason, pc: u32) -> Frame {
	return {reason, pc, pc + 2, 0x00F00000, 0x01000000, 0x01000000, 0x00E00000, 0x00F00000,
		0x00F00000, 0x01000000, 0, 0}
}

// Expects a halted handler on the trap stack with IE clear, and the frame holding expected.
expect_delivered :: proc(t: ^testing.T, system: ^Machine, state: State, expected: Frame, loc := #caller_location) {
	testing.expect_value(t, state.phase, cpu.Phase.Halted, loc)
	e := expected
	expect_ram(t, system, FRAME, {1, e.reason, e.pc, e.npc, e.dsp, e.rsp, e.fp, e.ds_limit, e.ds_base,
		e.rs_limit, e.rs_base, e.ie, e.fault_address}, loc)
	n := state.native
	testing.expect_value(t, n.dsp, TRAP_DS_BASE - 4, loc)
	testing.expect_value(t, n.tos, HANDLER_MARK, loc)
	testing.expect(t, n.ds_limit == TRAP_DS_LIMIT && n.ds_base == TRAP_DS_BASE, loc = loc)
	testing.expect(t, n.rs_limit == TRAP_RS_LIMIT && n.rs_base == TRAP_RS_BASE, loc = loc)
	testing.expect(t, n.rsp == TRAP_RS_BASE && state.a[12] == TRAP_RS_BASE, loc = loc)
	testing.expect_value(t, cpu.cons32_cpu_observe(system.cpu_state, .IE), 0, loc)
	testing.expect(t, n.fault_vector, loc = loc)
}

Trap_Case :: struct {
	reason:   u32,
	body:     proc(b: ^Builder),
	npc:      u32, // NPC minus the trapping opcode's address
	dsp:      u32,
	ds_limit: u32, // 0 for the initial limit
	ie:       u32,
}

TRAP_CASES :: [?]Trap_Case {
	{1, body_drop, 2, 0x00F00000, 0, 0},
	{2, body_overflow, 6, 0x00EFFFF8, 0x00EFFFF8, 0},
	{3, body_leave, 2, 0x00F00000, 0, 0},
	{4, body_enter, 6, 0x00F00000, 0, 0},
	{5, body_cons, 2, 0x00EFFFF8, 0, 0},
	{6, body_cdr, 2, 0x00EFFFFC, 0, 0},
	{7, body_unfix, 2, 0x00EFFFFC, 0, 0},
	{8, body_high_bits, 0, 0x00F00000, 0, 0},
	{9, body_divide, 2, 0x00EFFFF8, 0, 0},
	{10, body_interrupt, 0, 0x00F00000, 0, 0},
	{11, body_context, 6, 0x00F00000, 0, 1},
	{12, body_bus_error, 2, 0x00EFFFFC, 0, 0},
	{1, body_short_rot, 2, 0x00EFFFF8, 0, 0},
	{1, body_empty_rot, 2, 0x00F00000, 0, 0},
}

body_drop :: proc(b: ^Builder) {
	mark(b, "trap")
	op(b, .DROP)
}

// Two entries fill a data stack whose limit is two words below the base.
body_overflow :: proc(b: ^Builder) {
	lit(b, 0x00EFFFF8)
	with(b, .WRCTX, 2)
	lit(b, 1)
	lit(b, 2)
	mark(b, "trap")
	lit(b, 3)
}

body_leave :: proc(b: ^Builder) {
	mark(b, "trap")
	op(b, .LEAVE)
}

body_enter :: proc(b: ^Builder) {
	mark(b, "trap")
	with(b, .ENTER, 0xFFFFFFFF)
}

body_cons :: proc(b: ^Builder) {
	mark(b, "allocate")
	lit(b, 0)
	op(b, .DUP)
	mark(b, "trap")
	op(b, .CONS, .DROP)
	branch(b, .JMP, "allocate")
}

body_cdr :: proc(b: ^Builder) {
	lit(b, 0x00C00001)
	mark(b, "trap")
	op(b, .CDR)
}

body_unfix :: proc(b: ^Builder) {
	lit(b, 2)
	mark(b, "trap")
	op(b, .UNFIX)
}

// Patch a simple header with a nonzero extension in its byte slot.
body_high_bits :: proc(b: ^Builder) {
	lit(b, 0x105)
	branch(b, .LIT, "trap")
	op(b, .STOREH)
	branch(b, .JMP, "trap")
	mark(b, "trap")
	op(b, .HALT)
}

body_divide :: proc(b: ^Builder) {
	lit(b, 5)
	lit(b, 0)
	mark(b, "trap")
	op(b, .DIV)
}

// Timer 0 interrupts the spin with no interrupt handler set.
body_interrupt :: proc(b: ^Builder) {
	poke(b, 1, TIMER0_PERIOD)
	poke(b, 1, IRQ_ENABLE)
	op(b, .EI)
	mark(b, "trap")
	branch(b, .JMP, "trap")
}

// EI first, so the frame records IE = 1 while the handler runs with IE clear.
body_context :: proc(b: ^Builder) {
	op(b, .EI)
	mark(b, "trap")
	with(b, .RDCTX, 19)
}

// ROT's own depth check traps on two entries, which stay. On none, vector 1 traps.
body_short_rot :: proc(b: ^Builder) {
	lit(b, 1)
	lit(b, 2)
	mark(b, "trap")
	op(b, .ROT)
}

body_empty_rot :: proc(b: ^Builder) {
	mark(b, "trap")
	op(b, .ROT)
}

body_bus_error :: proc(b: ^Builder) {
	lit(b, 0x01000000)
	mark(b, "trap")
	op(b, .LOAD)
}

@(test)
trap_delivers_each_reason :: proc(t: ^testing.T) {
	for entry in TRAP_CASES {
		system: Machine
		if !testing.expect(t, init(&system)) {
			return
		}
		b: Builder
		install(&b)
		entry.body(&b)
		halting_handler(&b)
		pc := b.labels["trap"]
		state := run_native(t, &system, finish(&b), 20_000_000)
		expected := initial_frame(entry.reason, pc)
		expected.npc = pc + entry.npc
		expected.dsp = entry.dsp
		expected.ie = entry.ie
		if entry.ds_limit != 0 {
			expected.ds_limit = entry.ds_limit
		}
		if entry.reason == 12 {
			expected.fault_address = 0x01000000
		}
		testing.expectf(t, state.phase == .Halted, "reason %d: %v %v", entry.reason, state.phase, state.fault)
		expect_delivered(t, &system, state, expected)
		destroy(&system)
	}
}

// The frame and handler addresses A18 and A19.
trap_vector :: proc(system: ^Machine) -> [2]u32 {
	return {
		cpu.cons32_cpu_read_scratch(system.cpu_state, .A, 18),
		cpu.cons32_cpu_read_scratch(system.cpu_state, .A, 19),
	}
}

// Runs a trapping body with no handler on one image version.
run_trap_body :: proc(t: ^testing.T, body: proc(b: ^Builder)) -> (State, [2]u32) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return {}, {}
	}
	defer destroy(&system)
	b: Builder
	body(&b)
	state := run_native(t, &system, finish(&b), 20_000_000)
	return state, trap_vector(&system)
}

// With no handler, every trap stops with its specific reason.
@(test)
trap_halts_without_handler :: proc(t: ^testing.T) {
	for entry in TRAP_CASES {
		state, vector := run_trap_body(t, entry.body)
		testing.expect_value(t, state.phase, cpu.Phase.Faulted)
		if entry.reason == 12 {
			testing.expect_value(t, state.fault, cpu.Fault.Memory_Error)
		} else {
			testing.expect_value(t, state.fault, cpu.Fault.Micro_Trap)
			testing.expect_value(t, state.instruction >> 45 & 255, u64(entry.reason))
		}
		testing.expect_value(t, vector, [2]u32{0, 0})
	}
}

@(test)
packed_control_image_header :: proc(t: ^testing.T) {
	data := NATIVE_MICROCODE
	testing.expect_value(t, len(data), 34824)
	testing.expect_value(t, string(data[:8]), "C32U\x03\x00\x00\x00")
	_, valid := microcode.read_image(NATIVE_MICROCODE)
	testing.expect(t, valid)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
