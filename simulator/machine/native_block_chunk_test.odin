/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:testing"
import cpu "cons32:simulator/bindings"

// Fault reports, refusals and snapshots inside a chunk (ADR 0029). Behaviour only: no edge counts.
@(private = "file")
MAIL_OUT :: 0xF0055008

@(private = "file")
pattern_source :: proc(system: ^Machine, words: int) {
	for index in 0..<4 * words {
		system.ram[BLOCK_BUFFER + index] = u8(37 * index + 11)
	}
}

// Runs a loaded image until the CPU halts or faults.
@(private = "file")
run_loaded :: proc(t: ^testing.T, system: ^Machine) -> State {
	state := inspect(system)
	for state.phase != .Halted && state.phase != .Faulted && state.clocks < 1_000_000 {
		result, ok := run_clocks(system, MAX_CLOCKS)
		testing.expect(t, ok)
		state = result.state
	}
	return state
}

@(test)
block_hard_fault_reports_chunk_start_operands :: proc(t: ^testing.T) {
	RAM_END :: 0x01000000
	DESTINATION :: RAM_END - 39 * 4
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	install(&b)
	lit(&b, DESTINATION)
	lit(&b, BLOCK_BUFFER)
	lit(&b, 64)
	trap_pc := builder_pc(&b)
	op(&b, Opcode_Name(0x3e))
	op(&b, .HALT)
	halting_handler(&b)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	pattern_source(&system, 64)

	state := run_loaded(t, &system)
	expected := initial_frame(12, trap_pc)
	expected.dsp -= 12
	expected.fault_address = RAM_END
	expect_delivered(t, &system, state, expected)
	// The fault came in the chunk that started at word 32, so its operands remain.
	expect_ram(t, &system, expected.dsp, {64 - 32, BLOCK_BUFFER + 128, DESTINATION + 128})
	// Every word before the faulting one was stored.
	source := system.ram[BLOCK_BUFFER:BLOCK_BUFFER + 39 * 4]
	testing.expect(t, bytes.equal(source, system.ram[DESTINATION:RAM_END]))
}

@(test)
block_flagged_port_refusal_returns_exact_count :: proc(t: ^testing.T) {
	COUNT :: 40
	DRAINED :: 35
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	lit(&b, 0)
	with(&b, .WRCTX, 14)
	emit_block(&b, MAIL_OUT, BLOCK_BUFFER, COUNT, 0x42)
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	pattern_source(&system, COUNT)

	// The host drains the outbound slot until it has DRAINED words, so a later write in the
	// second chunk finds the slot full and is refused.
	received: [dynamic]u32
	defer delete(received)
	word: u32
	for _ in 0..<100_000 {
		if clock_edge(&system, nil) == .Idle {
			break
		}
		if len(received) < DRAINED && cpu.cons32_mail_receive(&system.devices[0], &word) != 0 {
			append(&received, word)
		}
	}
	if cpu.cons32_mail_receive(&system.devices[0], &word) != 0 {
		append(&received, word)
	}
	state := inspect(&system)
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect(t, len(received) > 32 && len(received) < COUNT)
	testing.expect_value(t, state.native.tos, u32(COUNT - len(received)))
	testing.expect_value(t, state.native.fault_count, u32(1))
	testing.expect_value(t, state.native.fault_first, u32(MAIL_OUT))
	for value, index in received {
		expect_ram(t, &system, BLOCK_BUFFER + 4 * u32(index), {value})
	}
}

@(private = "file")
Snapshot_Case :: struct {
	dst, source, opcode: u32,
}

// Snapshots a 33-unit block on the given edge after its dispatch, restores it in a second
// machine, and expects both to finish with identical machine state.
@(private = "file")
expect_snapshot_replay :: proc(t: ^testing.T, block: Snapshot_Case, edges: int) {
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
	lit(&b, block.dst)
	lit(&b, block.source)
	lit(&b, 33)
	address := builder_pc(&b)
	op(&b, Opcode_Name(block.opcode))
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	pattern_source(&system, 33)
	testing.expect(t, set_breakpoint(&system, address))
	_, hit := run_until(&system, 16_000)
	testing.expect_value(t, hit, Stop_Reason.Breakpoint)
	testing.expect(t, clear_breakpoint(&system, address))
	for _ in 0..<edges {
		clock_edge(&system, nil)
	}

	snapshot := make([]byte, snapshot_size(&system))
	defer delete(snapshot)
	if !testing.expect(t, save_snapshot(&system, snapshot) && restore_snapshot(&fork, snapshot)) {
		return
	}
	final, original_end := run_until(&system, 16_000)
	_, replay_end := run_until(&fork, 16_000)
	testing.expectf(t, original_end == .Halted && replay_end == .Halted, "opcode %02X edge %d: %v %v",
	                block.opcode, edges, original_end, replay_end)
	testing.expect_value(t, final.state.native.tos, u32(0))
	after := make([]byte, snapshot_size(&system))
	defer delete(after)
	replayed := make([]byte, snapshot_size(&fork))
	defer delete(replayed)
	testing.expect(t, save_snapshot(&system, after) && save_snapshot(&fork, replayed))
	testing.expectf(t, bytes.equal(after, replayed), "opcode %02X edge %d: replay differs",
	                block.opcode, edges)
}

@(test)
block_snapshot_inside_a_chunk_replays :: proc(t: ^testing.T) {
	blocks := [?]Snapshot_Case{
		{0x7400, BLOCK_BUFFER, 0x3e},
		{0x7401, BLOCK_BUFFER + 2, 0x3f},
		{0x7400, 0x11223344, 0x40},
		{0x7401, 0xa5, 0x41},
		{0xF005B004, BLOCK_BUFFER, 0x42},
	}
	for block in blocks {
		for edges in ([?]int{50, 120}) {
			expect_snapshot_replay(t, block, edges)
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
