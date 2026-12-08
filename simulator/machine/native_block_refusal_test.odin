/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

@(private = "file")
TIMER0_VALUE :: TIMER0_PERIOD + 4

@(test)
v5_1_flagged_block_read_never_writes_destination :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b := Builder{}
	poke(&b, 0x12345678, BLOCK_BUFFER)
	poke(&b, 0xabcdef01, BLOCK_BUFFER + 4)
	lit(&b, 0)
	with(&b, .WRCTX, 14)
	emit_block(&b, BLOCK_BUFFER, IRQ_ACK, 2, 0x3e)
	op(&b, .HALT)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect_value(t, state.native.tos, u32(2))
	testing.expect_value(t, state.native.fault_count, u32(1))
	testing.expect_value(t, state.native.fault_first, IRQ_ACK)
	testing.expect_value(t, state.native.fault_kind, u32(1))
	testing.expect_value(t, state.native.fault_reply, u32(1))
	testing.expect_value(t, state.native.fault_cause, u32(0))
	expect_ram(t, &system, BLOCK_BUFFER, {0x12345678, 0xabcdef01})
}

@(test)
v5_1_flagged_fill_preserves_partial_write :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b := Builder{}
	lit(&b, 0)
	with(&b, .WRCTX, 14)
	emit_block(&b, TIMER0_PERIOD, 56, 3, 0x40)
	with(&b, .RDCTX, 18)
	op(&b, .HALT)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect_value(t, state.native.tos, u32(0x101))
	testing.expect_value(t, state.native.nos, u32(2))
	testing.expect_value(t, state.native.fault_count, u32(1))
	testing.expect_value(t, state.native.fault_first, TIMER0_VALUE)
	testing.expect_value(t, state.native.fault_kind, u32(0x101))
	testing.expect_value(t, state.native.fault_cause, u32(0))
	reply := cpu.cons32_devices_bus_profile(
		&system.devices[0], .Read, TIMER0_PERIOD, 0, 0xf, cpu.BUS_PROFILE_V5_1,
	)
	testing.expect_value(t, reply, cpu.BUS_READY | 56)
}

// A strict refusal is a fault: the stack keeps the chunk-start operands, and the frame and the
// fault address latch name the refused access (ADR 0029).
@(test)
v5_1_strict_fill_keeps_chunk_operands :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b := Builder{}
	install(&b)
	trap_pc := builder_pc(&b) + 18
	emit_block(&b, TIMER0_PERIOD, 56, 3, 0x40)
	op(&b, .HALT)
	halting_handler(&b)
	state := run_native(t, &system, finish(&b))
	expected := initial_frame(14, trap_pc)
	expected.dsp -= 12
	expected.fault_address = TIMER0_VALUE
	expect_delivered(t, &system, state, expected)
	expect_ram(t, &system, FRAME + TRAP_CAUSE_OFFSET, {0x101})
	frame, found := read_trap_frame(&system)
	cause, present := frame.refusal_cause.?
	testing.expect(t, found && present && cause == 0x101)
	expect_ram(t, &system, expected.dsp, {3, 56, TIMER0_PERIOD})
	testing.expect_value(t, state.native.fault_count, u32(1))
	testing.expect_value(t, state.native.fault_first, TIMER0_VALUE)
	testing.expect_value(t, state.native.fault_kind, u32(0x101))
	testing.expect_value(t, state.native.fault_cause, u32(0x101))
}

@(test)
v5_1_storeh_checks_display_copper_lock_between_bytes :: proc(t: ^testing.T) {
	DISPLAY_COPPER_SELECT :: 0xf005c09c
	DISPLAY_COPPER_STATUS :: 0xf005c0a0
	FIRST_VBLANK :: 266667
	// Bank 0 is an empty valid list. Write after the END command.
	UNUSED_COPPER_WORD :: cpu.COPPER_BANK_BASE + 2 * cpu.COPPER_BANK_BYTES + 16
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b := Builder{}
	poke(&b, 1, DISPLAY_COPPER_SELECT)
	poke(&b, 0x11223344, UNUSED_COPPER_WORD)
	lit(&b, 0)
	with(&b, .WRCTX, 14)
	for value in ([?]u32{0xabcd, 0x5678}) {
		lit(&b, value)
		lit(&b, UNUSED_COPPER_WORD)
		op(&b, Opcode_Name(0x1d)) // STOREH
	}
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}

	// Advance the autonomous display to one edge before VBlank when the low byte
	// is already waiting. The next ordinary edge commits that write, then latches
	// the Copper bank. The same device rejects the high byte on its response edge.
	hit := false
	for edge in 0..<1024 {
		request := bus_request(&system)
		if request.command == .Write && request.address == UNUSED_COPPER_WORD &&
		   request.lanes == 1 && request.waited == 1 {
			testing.expect_value(t, request.data, u32(0xcd))
			for _ in 0..<(FIRST_VBLANK - edge - 1) {
				cpu.cons32_devices_tick(&system.devices[0])
			}
			clock_edge(&system, nil)
			hit = true
			break
		}
		clock_edge(&system, nil)
	}
	if !testing.expect(t, hit) {
		return
	}
	final, reason := run_until(&system, 1024)
	testing.expect_value(t, reason, Stop_Reason.Halted)
	state := final.state.native
	testing.expect_value(t, state.dsp, u32(0x00f00000))
	// First STOREH refused the high byte. Second refused low and skipped high.
	testing.expect_value(t, state.fault_count, u32(2))
	testing.expect_value(t, state.fault_first, u32(UNUSED_COPPER_WORD))
	testing.expect_value(t, state.fault_kind, u32(0x106))
	status := cpu.cons32_devices_bus_profile(
		&system.devices[0], .Read, DISPLAY_COPPER_STATUS, 0, 0xf, cpu.BUS_PROFILE_V5_1,
	)
	testing.expect_value(t, status, cpu.BUS_READY | 1)
	reply := cpu.cons32_video_bus_profile(
		&system.devices[0], .Read, UNUSED_COPPER_WORD, 0, 0xf, 1, cpu.BUS_PROFILE_V5_1,
	)
	testing.expect_value(t, reply, cpu.BUS_READY | 0x112233cd)
}

@(test)
v5_1_nested_refusal_keeps_the_first_frame_cause :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b := Builder{}
	install(&b)
	poke(&b, 1, TIMER0_VALUE)
	mark(&b, "handler")
	lit(&b, IRQ_ACK)
	op(&b, .LOAD, .HALT)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.fault, cpu.Fault.Micro_Trap)
	testing.expect_value(t, state.instruction >> 45 & 255, 14)
	testing.expect_value(t, state.native.fault_cause, 1)
	frame, found := read_trap_frame(&system)
	cause, present := frame.refusal_cause.?
	testing.expect(t, found && frame.reason == 14 && frame.fault_address == TIMER0_VALUE &&
		present && cause == 0x101)
}

// Flagged refusals on the last unit of a chunk, and in the byte loops: each consumes the three
// operands and returns the exact count outstanding, the refused unit included. TIMER0_VALUE,
// the word after TIMER0_PERIOD, refuses stores, and so does IRQ PENDING, the word after font
// RAM, to the byte loops. IRQ_ACK refuses loads.
@(test)
v6_flagged_refusal_counts_at_chunk_end_and_in_byte_loops :: proc(t: ^testing.T) {
	Refusal :: struct {
		dst, source, count, opcode, result: u32,
	}
	FONT_END :: u32(0xf005a000)
	cases := [?]Refusal{
		{TIMER0_PERIOD, 56, 2, 0x40, 1},               // FILLW, the chunk's last unit
		{TIMER0_PERIOD, BLOCK_BUFFER, 2, 0x3e, 1},     // MOVEW, the chunk's last unit
		{FONT_END - 2, BLOCK_BUFFER, 3, 0x3f, 1},      // MOVEB, the chunk's last unit
		{FONT_END - 3, BLOCK_BUFFER, 5, 0x3f, 2},      // MOVEB, mid-chunk
		{BLOCK_BUFFER, IRQ_ACK, 3, 0x3f, 3},           // MOVEB, a refused load
		{FONT_END - 2, 0x5a, 3, 0x41, 1},              // FILLB, the chunk's last unit
		{FONT_END - 3, 0x5a, 5, 0x41, 2},              // FILLB, mid-chunk
	}
	for entry, index in cases {
		system: Machine
		if !testing.expect(t, init(&system)) {
			return
		}
		defer destroy(&system)
		b := Builder{}
		poke(&b, 0x12345678, BLOCK_BUFFER)
		poke(&b, 0x9abcdef0, BLOCK_BUFFER + 4)
		lit(&b, 0)
		with(&b, .WRCTX, 14)
		emit_block(&b, entry.dst, entry.source, entry.count, entry.opcode)
		op(&b, .HALT)
		state := run_native(t, &system, finish(&b))
		testing.expectf(t, state.phase == .Halted && state.native.tos == entry.result,
		                "case %d: phase %v result %d", index, state.phase, state.native.tos)
		testing.expectf(t, state.native.dsp == 0x00f00000 - 4, "case %d: dsp %08X", index,
		                state.native.dsp)
		testing.expectf(t, state.native.fault_count == 1, "case %d: %d refusals", index,
		                state.native.fault_count)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
