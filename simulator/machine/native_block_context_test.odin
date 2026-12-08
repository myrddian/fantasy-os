/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:testing"
import "cons32:native"
import cpu "cons32:simulator/bindings"

@(test)
v5_1_block_interrupt_can_switch_stacks :: proc(t: ^testing.T) {
	BASE :: 0x00f00000
	ALT_BASE :: 0x00f10000
	DESTINATION :: 0x7400
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b := Builder{}
	branch(&b, .LIT, "irq")
	op(&b, .SETIVEC)
	poke(&b, 200, TIMER0_PERIOD)
	poke(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	emit_block(&b, DESTINATION, BLOCK_BUFFER, 65, 0x3e)
	op(&b, .HALT)
	mark(&b, "irq")
	poke(&b, 0, TIMER0_PERIOD)
	poke(&b, 1, IRQ_ACK)
	op(&b, .SPILL)
	with(&b, .RDCTX, 0)
	record(&b, 1, 0)
	for index in 0..<3 {
		lit(&b, BASE - 12 + 4 * u32(index))
		op(&b, .LOAD)
		record(&b, 1, index + 1)
	}
	lit(&b, ALT_BASE)
	with(&b, .WRCTX, 3)
	lit(&b, ALT_BASE)
	with(&b, .WRCTX, 0)
	// A second task executes a block, overwriting every transient block scratch value it uses.
	emit_block(&b, 0x7900, 0x11223344, 4, 0x40)
	record(&b, 1, 4)
	lit(&b, BASE)
	with(&b, .WRCTX, 3)
	lit(&b, RESULTS)
	op(&b, .LOAD)
	with(&b, .WRCTX, 0)
	op(&b, .IRET)

	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	source := system.ram[BLOCK_BUFFER:BLOCK_BUFFER + 260]
	for &value, index in source {
		value = u8(index + 31)
	}
	result, reason := run_until(&system, 16_000)
	testing.expect_value(t, reason, Stop_Reason.Halted)
	testing.expect_value(t, result.state.native.tos, u32(0))
	expect_ram(t, &system, RESULTS, {BASE - 12, 33, BLOCK_BUFFER + 128, DESTINATION + 128, 0})
	expect_ram(t, &system, 0x7900, {0x11223344, 0x11223344, 0x11223344, 0x11223344})
	testing.expect(t, bytes.equal(source, system.ram[DESTINATION:DESTINATION + len(source)]))
}

@(test)
v5_1_block_breakpoints_steps_and_snapshot :: proc(t: ^testing.T) {
	DESTINATION :: 0x7400
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)

	b := Builder{}
	emit_block(&b, DESTINATION, BLOCK_BUFFER, 65, 0x3e)
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	source := system.ram[BLOCK_BUFFER:BLOCK_BUFFER + 260]
	for &value, index in source {
		value = u8(index * 11)
	}
	testing.expect(t, set_breakpoint(&system, 18))
	first, hit := run_until(&system, 16_000)
	testing.expect_value(t, hit, Stop_Reason.Breakpoint)
	testing.expect_value(t, first.state.native.tos, u32(65))
	second, again := run_until(&system, 16_000)
	testing.expect_value(t, again, Stop_Reason.Breakpoint)
	testing.expect_value(t, second.state.native.tos, u32(33))
	third := step_native(&system)
	testing.expect_value(t, third.state.native.tos, u32(1))
	testing.expect_value(t, third.state.native.ir_address, u32(18))
	// Both runs are one full 32-unit chunk from the same state. Edge counts are measured by
	// make bench-blocks, not checked here.
	testing.expect_value(t, third.clocks, second.clocks)
	testing.expect(t, bytes.equal(source[:256], system.ram[DESTINATION:DESTINATION + 256]))

	// Capture a nonterminal state inside the tail's final RAM write.
	pending := false
	for _ in 0..<200 {
		clock_edge(&system, nil)
		bus := inspect(&system).bus
		if bus.command == cpu.Bus_Command.Write && bus.address == DESTINATION + 256 {
			pending = true
			break
		}
	}
	if !testing.expect(t, pending) {
		return
	}
	snapshot := make([]byte, snapshot_size(&system))
	defer delete(snapshot)
	if !testing.expect(t, save_snapshot(&system, snapshot) && restore_snapshot(&fork, snapshot)) {
		return
	}
	testing.expect_value(t, fork.version, native.VERSION_V6)
	testing.expect_value(t, inspect(&fork).native.bus_profile, cpu.BUS_PROFILE_V5_1)
	final, original_end := run_until(&system, 16_000)
	replay, replay_end := run_until(&fork, 16_000)
	testing.expect_value(t, original_end, Stop_Reason.Halted)
	testing.expect_value(t, replay_end, original_end)
	testing.expect_value(t, replay.state.clocks, final.state.clocks)
	testing.expect_value(t, final.state.native.tos, u32(0))
	testing.expect_value(t, replay.state.native.tos, u32(0))
	testing.expect(t, bytes.equal(source, system.ram[DESTINATION:DESTINATION + len(source)]))
	testing.expect(t, bytes.equal(source, fork.ram[DESTINATION:DESTINATION + len(source)]))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
