/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:slice"
import "core:testing"
import cpu "cons32:simulator/bindings"

// Rectangles across interrupts, a sealed draw page and snapshots (ADR 0029 Review Focus 1, 2
// and 5). Behaviour only: no edge counts.
@(private = "file")
DRAW_PAGE :: u32(0xf0100000)
@(private = "file")
BUFFER_CONTROL :: u32(0xf005c0a4)
@(private = "file")
FRAME_COUNTER :: u32(0xf005c008)
@(private = "file")
FLIP :: u32(0xf005c0ac)
@(private = "file")
RASTER_1024 :: u32(2)
@(private = "file")
RECT_COUNTER :: RESULTS + 0x40
@(private = "file")
SECOND_DESC :: RECT_DESC + 0x40

// Starts the timer, runs one rectangle with interrupts enabled and halts with its result
// recorded. The handler counts, acknowledges and returns. With a period, the timer is
// periodic; a clobbering handler instead runs its own FILLR and MOVEK, which reuse every
// scratch register, and rearms a one-shot timer.
@(private = "file")
interrupted_program :: proc(opcode, period: u32, clobber: bool) -> []byte {
	b := Builder{}
	branch(&b, .LIT, "handler")
	op(&b, .SETIVEC)
	poke(&b, period, TIMER0_PERIOD)
	poke(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	lit(&b, RECT_DESC)
	op(&b, Opcode_Name(opcode))
	op(&b, .DI)
	record(&b, 1)
	poke(&b, 0, TIMER0_PERIOD)
	op(&b, .HALT)
	mark(&b, "handler")
	lit(&b, RECT_COUNTER)
	op(&b, .LOAD)
	lit(&b, 1)
	op(&b, .ADD)
	lit(&b, RECT_COUNTER)
	op(&b, .STORE)
	if clobber {
		poke(&b, 0, TIMER0_PERIOD)
		for code in ([?]u32{FILLR, MOVEK}) {
			lit(&b, SECOND_DESC)
			op(&b, Opcode_Name(code), .DROP)
		}
		poke(&b, period, TIMER0_PERIOD)
	}
	poke(&b, 1, IRQ_ACK)
	op(&b, .IRET)
	return finish(&b)
}

@(private = "file")
expect_interrupted_rect :: proc(t: ^testing.T, opcode: u32, rect: Rect, period: u32, clobber: bool) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	image := interrupted_program(opcode, period, clobber)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	rect_patterns(system.ram)
	put_rect(system.ram, RECT_DESC, rect)
	// The handler's rectangles write 0x280000 onwards, outside the checked areas.
	second := Rect{0x280001, 0x290003, 16, 16, 9, 7, 0, 0}
	put_rect(system.ram, SECOND_DESC, second)
	expected := slice.clone(system.ram)
	defer delete(expected)
	reference_rect(expected, opcode, rect)

	result, reason := run_until(&system, 8_000_000)
	testing.expect_value(t, reason, Stop_Reason.Halted)
	expect_ram(t, &system, RESULTS, {0})
	count, _ := peek_ram_word(&system, RECT_COUNTER)
	testing.expectf(t, count > 8, "opcode %02X: only %d interrupts", opcode, count)
	testing.expect_value(t, result.state.native.dsp, u32(0x00f00000))
	area := [2]u32{RECT_SOURCE, 0x280000}
	testing.expectf(t, bytes.equal(system.ram[area[0]:area[1]], expected[area[0]:area[1]]),
	                "opcode %02X: rectangle differs after interrupts", opcode)
}

@(test)
rect_interrupts_resume_exactly :: proc(t: ^testing.T) {
	// 16 words a row: every 32-word chunk ends exactly at a row end.
	expect_interrupted_rect(t, MOVER, {RECT_TARGET, RECT_SOURCE, 256, 64, 64, 64, 0, 0}, 100, false)
	// 32-byte chunks: half the chunk ends fall inside a row.
	expect_interrupted_rect(t, MOVER, {RECT_TARGET + 1, RECT_SOURCE, 256, 64, 64, 64, 0, 0}, 100, false)
	expect_interrupted_rect(t, MOVER, {RECT_TARGET, RECT_SOURCE, 256, 48, 48, 64, 0, 0}, 100, false)
	expect_interrupted_rect(t, FILLR, {RECT_TARGET + 3, 0x5c, 256, 0, 61, 64, 0, 0}, 100, false)
	expect_interrupted_rect(t, MOVEK, {RECT_TARGET + 2, RECT_SOURCE + 1, 256, 64, 64, 64, 0, 0}, 100, false)
	for opcode in ([?]u32{MOVER, FILLR, MOVEK}) {
		rect := Rect{RECT_TARGET + 1, RECT_SOURCE, 256, 64, 64, 64, 0, 0}
		if opcode == FILLR {
			rect.src = 0xa9
		}
		expect_interrupted_rect(t, opcode, rect, 400, true)
	}
}

// Enables the buffered 1024 x 768 raster and waits for the vertical blank that activates it.
// A one-shot timer then interrupts the rectangle, and its handler requests a flip, which seals
// the draw page under the rest of the rectangle.
@(private = "file")
sealing_program :: proc(strict: bool) -> (image: []byte, trap_pc: u32) {
	b := Builder{}
	install(&b)
	poke(&b, RASTER_1024, BUFFER_CONTROL)
	mark(&b, "wait")
	lit(&b, FRAME_COUNTER)
	op(&b, .LOAD)
	branch(&b, .JZ, "wait")
	if !strict {
		lit(&b, 0)
		with(&b, .WRCTX, 14)
	}
	branch(&b, .LIT, "irq")
	op(&b, .SETIVEC)
	poke(&b, 300, TIMER0_PERIOD)
	poke(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	lit(&b, RECT_DESC)
	trap_pc = builder_pc(&b)
	op(&b, Opcode_Name(MOVER))
	with(&b, .RDCTX, 18)
	op(&b, .DI)
	record(&b, 2)
	op(&b, .HALT)
	halting_handler(&b)
	mark(&b, "irq")
	poke(&b, 0, TIMER0_PERIOD)
	poke(&b, 1, IRQ_ACK)
	poke(&b, RASTER_1024, FLIP)
	op(&b, .IRET)
	return finish(&b), trap_pc
}

@(private = "file")
draw_page_word :: proc(system: ^Machine, address: u32) -> u32 {
	reply := cpu.cons32_video_bus_profile(&system.devices[0], .Read, address, 0, 0xf, 1,
	                                      cpu.BUS_PROFILE_V5_1)
	return u32(reply)
}

// A rectangle into a sealed draw page stops at the first refused unit, as a plain store to
// that page does. With strict set it delivers reason 14, and flagged it returns the exact count
// left. Either way the descriptor names the start of the chunk holding the first unwritten unit.
@(test)
rect_into_sealed_draw_page :: proc(t: ^testing.T) {
	WORDS_PER_ROW :: 16
	ROWS :: 16
	for strict in ([?]bool{true, false}) {
		system: Machine
		if !testing.expect(t, init(&system)) {
			return
		}
		defer destroy(&system)
		image, trap_pc := sealing_program(strict)
		defer delete(image)
		if !testing.expect(t, load_native(&system, image)) {
			return
		}
		rect_patterns(system.ram)
		rect := Rect{DRAW_PAGE, RECT_SOURCE, 1024, 4 * WORDS_PER_ROW, 4 * WORDS_PER_ROW, ROWS, 0, 0}
		put_rect(system.ram, RECT_DESC, rect)
		state, reason := run_until(&system, 2_000_000)
		testing.expect_value(t, reason, Stop_Reason.Halted)

		next, _ := peek_ram_word(&system, RECT_DESC)
		row := (next - DRAW_PAGE) / 1024
		column := (next - DRAW_PAGE) % 1024
		testing.expectf(t, column < 64 && column % 4 == 0 && next > DRAW_PAGE && row < ROWS,
		                "strict %v: descriptor names %08X", strict, next)
		expect_ram(t, &system, RECT_DESC, {next, RECT_SOURCE + row * 64 + column, 1024, 64, 64, ROWS - row,
			column, 0})
		if strict {
			expected := initial_frame(14, trap_pc)
			expected.dsp -= 4
			expected.fault_address = next
			expected.ie = 1
			expect_delivered(t, &system, state.state, expected)
		} else {
			expect_ram(t, &system, RESULTS, {0x107, (ROWS - row) * WORDS_PER_ROW - column / 4})
		}
		// Every unit before the refused one is in the page, and nothing after it.
		for y in u32(0)..<ROWS {
			for x in u32(0)..<WORDS_PER_ROW {
				source, _ := peek_ram_word(&system, RECT_SOURCE + 64 * y + 4 * x)
				want := source if y < row || (y == row && 4 * x < column) else 0
				testing.expect_value(t, draw_page_word(&system, DRAW_PAGE + 1024 * y + 4 * x), want)
			}
		}
	}
}

// Snapshots each rectangle operation on the given edge after its dispatch, restores it in a
// second machine, and expects both to finish with identical machine state (R1).
@(private = "file")
expect_rect_snapshot_replay :: proc(t: ^testing.T, opcode: u32, rect: Rect, edges: int) {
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
	lit(&b, RECT_DESC)
	address := builder_pc(&b)
	op(&b, Opcode_Name(opcode))
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	rect_patterns(system.ram)
	put_rect(system.ram, RECT_DESC, rect)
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
	final, original_end := run_until(&system, 200_000)
	_, replay_end := run_until(&fork, 200_000)
	testing.expectf(t, original_end == .Halted && replay_end == .Halted, "opcode %02X edge %d: %v %v",
	                opcode, edges, original_end, replay_end)
	testing.expect_value(t, final.state.native.tos, u32(0))
	after := make([]byte, snapshot_size(&system))
	defer delete(after)
	replayed := make([]byte, snapshot_size(&fork))
	defer delete(replayed)
	testing.expect(t, save_snapshot(&system, after) && save_snapshot(&fork, replayed))
	testing.expectf(t, bytes.equal(after, replayed), "opcode %02X edge %d: replay differs", opcode, edges)
}

@(test)
rect_snapshot_inside_a_chunk_replays :: proc(t: ^testing.T) {
	rects := [?]struct {
		opcode: u32,
		rect:   Rect,
	}{
		{MOVER, {RECT_TARGET, RECT_SOURCE, 64, 40, 40, 6, 0, 0}},
		{MOVER, {RECT_TARGET + 1, RECT_SOURCE + 2, 64, 40, 37, 6, 0, 0}},
		{FILLR, {RECT_TARGET + 3, 0x77, 64, 0, 37, 6, 0, 0}},
		{MOVEK, {RECT_TARGET + 1, RECT_SOURCE, 64, 40, 37, 6, 0, 0}},
	}
	for entry in rects {
		for edges in ([?]int{30, 90, 150, 260, 420}) {
			expect_rect_snapshot_replay(t, entry.opcode, entry.rect, edges)
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
