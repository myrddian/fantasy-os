/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// Review Focus 5 of the glyph-plane plan: a STORE, a MOVEW and a MOVER into the Blitter's
// destination during a blit each wait, complete on the edge after the blit retires with the
// idle-Blitter result, and raise no trap. A Blitter lock is not a refusal (ruling G-R2).

@(private = "file")
Wait_Edge :: struct {
	clock:     u64,
	ready:     bool,
	failed:    bool,
	refusal:   u32,
	remaining: u32,
}

@(private = "file")
WAIT_EDGES :: 8192

@(thread_local, private = "file")
wait_devices: ^u8
@(thread_local, private = "file")
wait_edges: [WAIT_EDGES]Wait_Edge
@(thread_local, private = "file")
wait_count: int

// Records the draw-page edges, with BLIT_REMAINING after each edge's device tick.
@(private = "file")
wait_trace :: proc(edge: Bus_Edge) {
	address := edge.request.address
	if address < SIGNAL_DRAW || address >= SIGNAL_DRAW + cpu.HIRES_BYTES || wait_count == WAIT_EDGES {
		return
	}
	wait_edges[wait_count] = {
		clock     = edge.clock,
		ready     = edge.ready,
		failed    = edge.failed,
		refusal   = edge.refusal,
		remaining = signal_peek(wait_devices, 0x0cc),
	}
	wait_count += 1
}

@(private = "file")
wait_program :: proc(b: ^Builder, kind: int) {
	switch kind {
	case 0:
		lit(b, 0x11223344)
		lit(b, SIGNAL_DRAW + 8)
		op(b, .STORE)
	case 1:
		emit_block(b, SIGNAL_DRAW + 1024, BLOCK_BUFFER, 4, 0x3e)
	case 2:
		lit(b, RECT_DESC)
		op(b, Opcode_Name(MOVER))
	}
	op(b, .HALT)
}

@(private = "file")
wait_expect_data :: proc(t: ^testing.T, state: ^u8, kind: int) {
	fill := u32(0x21212121)
	switch kind {
	case 0:
		testing.expect_value(t, u32(signal_read(state, SIGNAL_DRAW + 8)), u32(0x11223344))
		testing.expect_value(t, u32(signal_read(state, SIGNAL_DRAW + 12)), fill)
	case 1:
		for word in u32(0)..<4 {
			testing.expect_value(t, u32(signal_read(state, SIGNAL_DRAW + 1024 + 4 * word)), 0xa0b0c0d0 + word)
		}
		testing.expect_value(t, u32(signal_read(state, SIGNAL_DRAW + 1040)), fill)
	case 2:
		for row in u32(0)..<2 {
			for word in u32(0)..<2 {
				got := u32(signal_read(state, SIGNAL_DRAW + 2048 + 1024 * row + 4 * word))
				testing.expect_value(t, got, 0x01010101 * (2 * row + word + 1))
			}
			testing.expect_value(t, u32(signal_read(state, SIGNAL_DRAW + 2056 + 1024 * row)), fill)
		}
	}
}

// The draw-page edges up to the first ready one: all waited, the last waiting edge retired the
// blit, and the next edge completed without an error or refusal.
@(private = "file")
wait_expect_edges :: proc(t: ^testing.T, kind: int) {
	first_ready := -1
	for index in 0..<wait_count {
		edge := wait_edges[index]
		testing.expectf(t, !edge.failed && edge.refusal == 0, "case %d: edge %d failed", kind, index)
		if edge.ready && first_ready < 0 {
			first_ready = index
		}
	}
	if !testing.expectf(t, first_ready > 1, "case %d: first ready draw-page edge %d", kind, first_ready) {
		return
	}
	retired := wait_edges[first_ready - 1]
	done := wait_edges[first_ready]
	testing.expectf(t, retired.remaining == 0 && wait_edges[first_ready - 2].remaining == 1,
	                "case %d: retirement edge not the last wait", kind)
	testing.expect_value(t, done.clock, retired.clock + 1)
	for index in 0..<first_ready {
		testing.expect(t, !wait_edges[index].ready)
	}
}

@(test)
blitter_destination_waits_for_store_movew_and_mover :: proc(t: ^testing.T) {
	for kind in 0..<3 {
		system: Machine
		if !testing.expect(t, init(&system)) {
			return
		}
		defer destroy(&system)
		b := Builder{}
		wait_program(&b, kind)
		image := finish(&b)
		defer delete(image)
		if !testing.expect(t, load_native(&system, image)) {
			return
		}
		for word in u32(0)..<4 {
			put_word(system.ram, BLOCK_BUFFER + 4 * word, 0xa0b0c0d0 + word)
		}
		for index in u32(0)..<16 {
			system.ram[RECT_SOURCE + index] = u8(index / 4 + 1)
		}
		put_rect(system.ram, RECT_DESC, {SIGNAL_DRAW + 2048, RECT_SOURCE, 1024, 8, 8, 2, 0, 0})

		state := &system.devices[0]
		signal_buffered(t, state)
		signal_start(t, state, 2)
		wait_devices = state
		wait_count = 0
		for _ in 0..<2 * SIGNAL_FILL_EDGES {
			if clock_edge(&system, wait_trace) == .Idle {
				break
			}
		}
		inspected := inspect(&system)
		testing.expectf(t, inspected.phase == .Halted && inspected.fault == .None, "case %d: %v %v", kind,
		                inspected.phase, inspected.fault)
		testing.expect_value(t, inspected.native.fault_count, u32(0))
		if kind != 0 {
			// The block result: no units outstanding.
			testing.expect_value(t, inspected.native.tos, u32(0))
		}
		wait_expect_edges(t, kind)
		wait_expect_data(t, state, kind)
	}
}

// The MCP step_microinstruction contract (README): each step completes one microinstruction,
// even the one whose STORE waits 4,000-odd edges on the Blitter's destination lock.
@(test)
step_microinstruction_completes_a_blitter_wait :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	wait_program(&b, 0)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	state := &system.devices[0]
	signal_buffered(t, state)
	signal_start(t, state, 2)

	longest: u64
	for _ in 0..<1000 {
		step := step_microinstruction(&system)
		if step.state.phase == .Halted {
			break
		}
		testing.expect_value(t, step.retired, u64(1))
		testing.expect_value(t, step.state.fault, cpu.Fault.None)
		longest = max(longest, step.clocks)
	}
	testing.expect_value(t, inspect(&system).phase, cpu.Phase.Halted)
	// One step held the whole wait, past the 256-clock cap that applies to other steps.
	testing.expectf(t, longest > MAX_CLOCKS_PER_MICROINSTRUCTION, "longest step %d clocks", longest)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	wait_expect_data(t, state, 0)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
