/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// The Blitter descriptor queue, peripherals v11 (ADR 0031 §3, rulings B-R2 and B-R3).

@(private = "file")
LONG :: 200
@(private = "file")
TILES :: 25

@(private = "file")
long_entry :: proc(i: u32) -> (tile, x, y: u32) {
	return i % TILES, (i * 37) % 1000, (i * 53) % 700
}

@(private = "file")
long_single_starts :: proc(t: ^testing.T, s: ^u8) {
	for i in 0 ..< u32(LONG) {
		tile, x, y := long_entry(i)
		signal_reg(t, s, 0x0d0, SIGNAL_SCRATCH + 64 * tile)
		signal_reg(t, s, 0x0d8, 0)
		signal_reg(t, s, 0x0e0, 8)
		signal_reg(t, s, 0x0d4, SIGNAL_DRAW)
		signal_reg(t, s, 0x0dc, y << 16 | x)
		signal_reg(t, s, 0x0e4, 0)
		signal_reg(t, s, 0x0e8, 8 << 16 | 8)
		signal_reg(t, s, 0x0c4, 1)
		testing.expect_value(t, signal_peek(s, 0x0c8), queue_copy_edges(x))
		signal_ticks(s, queue_copy_edges(x))
	}
}

// A queue of 200 copies draws what 200 single STARTs draw, takes the sum of its entries plus 48
// edges per descriptor, and raises PENDING bit 7 once, on its last edge.
@(test)
queue_of_200_copies_equals_200_starts :: proc(t: ^testing.T) {
	queued := queue_rig(t)
	defer delete(queued)
	single := queue_rig(t)
	defer delete(single)
	q, s := &queued[0], &single[0]
	queue_tiles(t, q, TILES)
	queue_tiles(t, s, TILES)

	entries: [LONG]Descriptor
	total := u32(0)
	for i in 0 ..< u32(LONG) {
		tile, x, y := long_entry(i)
		entries[i] = queue_copy(tile, x, y)
		total += queue_copy_edges(x) + QUEUE_FETCH_EDGES
	}
	queue_chain(t, q, entries[:])
	signal_reg(t, q, QUEUE_REG, queue_descriptor_at(0))
	testing.expect_value(t, signal_peek(q, QUEUE_REG), queue_descriptor_at(0))
	testing.expect_value(t, queue_status(q), u32(1))
	testing.expect_value(t, signal_peek(q, 0x0c0) & 1, u32(1))
	testing.expect_value(t, signal_peek(q, 0x0cc), u32(0))
	// The first entry is admitted on the 48th fetch edge, and its operation counts down after it.
	_, x0, _ := long_entry(0)
	queue_ticks(t, q, QUEUE_FETCH_EDGES)
	testing.expect_value(t, signal_peek(q, 0x0c8), queue_copy_edges(x0) + QUEUE_FETCH_EDGES)
	testing.expect_value(t, signal_peek(q, 0x0cc), queue_copy_edges(x0))
	testing.expect_value(t, cpu.cons32_devices_valid(q), u32(1))

	// BUSY stays set through every descriptor read, and the interrupt rises once, at the end.
	rises, last := queue_ticks(t, q, total - QUEUE_FETCH_EDGES - 1)
	testing.expect_value(t, rises, u32(0))
	testing.expect_value(t, signal_peek(q, 0x0c0) & 1, u32(1))
	testing.expect_value(t, queue_status(q), u32(LONG - 1) << 16 | 1)
	testing.expect_value(t, cpu.cons32_devices_valid(q), u32(1))
	rises, last = queue_ticks(t, q, 1)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, signal_peek(q, 0x0c0) & 1, u32(0))
	testing.expect_value(t, signal_peek(q, 0x0cc), u32(0))
	testing.expect_value(t, queue_status(q), u32(LONG) << 16)
	rises, last = queue_ticks(t, q, 1000)
	testing.expect_value(t, rises, u32(0))

	long_single_starts(t, s)
	for address := SIGNAL_DRAW; address < SIGNAL_DRAW + 1024 * 768; address += 4 {
		if signal_read(q, address) != signal_read(s, address) {
			testing.expectf(t, false, "pixels differ at %x", address)
			break
		}
	}
	_, x, y := long_entry(LONG - 1)
	testing.expect_value(t, queue_draw_byte(q, x + 3, y + 2), queue_tile_byte((LONG - 1) % TILES, 3, 2))
}

// Entry 5, the sixth, is refused with result 5: after its fetch the queue stops with count 5,
// raises the interrupt once, and entries 6 and 7 never run (Review Focus 1).
@(test)
queue_stops_at_a_refused_entry :: proc(t: ^testing.T) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]
	entries: [8]Descriptor
	completed := u32(0)
	for i in 0 ..< u32(8) {
		entries[i] = queue_fill(16 * i, 40, 0x40 + i)
		if i < 5 {
			completed += queue_fill_edges(16 * i) + QUEUE_FETCH_EDGES
		}
	}
	// Scratch to scratch with intersecting intervals and unequal strides.
	entries[5] = {SIGNAL_SCRATCH + 0x100, SIGNAL_SCRATCH + 0x104, 0, 0, 8, 16, 8 << 16 | 8, 0, 0, 0, 1, 0}
	queue_chain(t, state, entries[:])
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))

	rises, _ := queue_ticks(t, state, completed + QUEUE_FETCH_EDGES - 1)
	testing.expect_value(t, rises, u32(0))
	testing.expect_value(t, queue_status(state), u32(5) << 16 | 1)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	testing.expect_value(t, signal_peek(state, 0x0c0) & 1, u32(1))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	rises, _ = queue_ticks(t, state, 1)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, queue_status(state), u32(5) << 16 | 5 << 4)
	testing.expect_value(t, signal_peek(state, 0x0c0), u32(5) << 4)
	// The refused entry's words were loaded; it took only its fetch.
	testing.expect_value(t, signal_peek(state, 0x0d4), SIGNAL_SCRATCH + 0x104)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	rises, _ = queue_ticks(t, state, 2000)
	testing.expect_value(t, rises, u32(0))
	for i in 0 ..< u32(8) {
		expected := i < 5 ? u8(0x40 + i) : u8(0)
		testing.expect_value(t, queue_draw_byte(state, 16 * i + 7, 47), expected)
	}
}

// An invalid descriptor stops the queue with result 7, and an empty entry still reads its
// descriptor.
@(test)
queue_invalid_and_empty_entries :: proc(t: ^testing.T) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]

	// An invalid descriptor stops the queue with result 7 and loads nothing.
	bad := [2]Descriptor{queue_fill(0, 100, 9), queue_fill(0, 120, 9)}
	bad[1][10] = 6
	queue_chain(t, state, bad[:])
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	testing.expect_value(t, queue_status(state), u32(1))
	queue_ticks(t, state, queue_fill_edges(0) + 2 * QUEUE_FETCH_EDGES)
	testing.expect_value(t, queue_status(state), u32(1) << 16 | 7 << 4)
	testing.expect_value(t, signal_peek(state, 0x0dc), u32(100) << 16)
	testing.expect_value(t, signal_peek(state, 0x0c0), u32(0))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	testing.expect_value(t, queue_draw_byte(state, 0, 120), u8(0))

	// An empty entry still reads its descriptor: 48 edges and no locks.
	empty := [2]Descriptor{queue_fill(2000, 0, 3), queue_fill(0, 200, 3)}
	queue_chain(t, state, empty[:])
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	rises, _ := queue_ticks(t, state, QUEUE_FETCH_EDGES)
	testing.expect_value(t, rises, u32(0))
	// The empty entry retired on its admission edge, the fetch's last.
	testing.expect_value(t, signal_peek(state, 0x0c8), QUEUE_FETCH_EDGES)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	testing.expect_value(t, queue_status(state), u32(1) << 16 | 1)
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	rises, _ = queue_ticks(t, state, queue_fill_edges(0) + QUEUE_FETCH_EDGES)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, queue_status(state), u32(2) << 16)
	testing.expect_value(t, queue_draw_byte(state, 0, 200), u8(3))
}

// With BLIT_QUEUE_CONTROL bit 0, the queue waits and its first entry is admitted on the
// vertical-blank edge, after the flip, so it draws into the page the flip has just freed.
@(test)
queue_starts_at_the_vertical_blank_after_the_flip :: proc(t: ^testing.T) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]
	signal_write(t, state, SIGNAL_DRAW + 40 * 1024 + 40, 0x11111111)
	entry := [1]Descriptor{queue_fill(40, 40, 0x77)}
	queue_chain(t, state, entry[:])
	signal_reg(t, state, 0x0ac, 2)
	signal_reg(t, state, QUEUE_CONTROL_REG, 1)
	testing.expect_value(t, signal_peek(state, QUEUE_CONTROL_REG), u32(1))
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	testing.expect_value(t, queue_status(state), u32(3))
	testing.expect_value(t, signal_peek(state, QUEUE_CONTROL_REG), u32(0))
	testing.expect_value(t, signal_peek(state, 0x0c0) & 1, u32(1))
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	// A START while the queue waits finds the Blitter busy.
	signal_reg(t, state, 0x0c4, 2)
	testing.expect_value(t, signal_peek(state, 0x0c0), u32(1) << 4 | 1)

	frame := signal_peek(state, 0x008)
	front := signal_peek(state, 0x0a8) >> 4 & 3
	edges := queue_fill_edges(40) + QUEUE_FETCH_EDGES
	for _ in 0 ..< 300_000 {
		cpu.cons32_devices_tick(state)
		if queue_status(state) & 2 == 0 {
			break
		}
		testing.expect_value(t, signal_peek(state, 0x008), frame)
	}
	// The vertical-blank edge serviced the flip and was the first fetch edge.
	testing.expect_value(t, signal_peek(state, 0x008), frame + 1)
	testing.expect_value(t, signal_peek(state, 0x0a8) >> 4 & 3, front ~ 2)
	testing.expect_value(t, queue_status(state), u32(1))
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	queue_ticks(t, state, QUEUE_FETCH_EDGES - 1)
	testing.expect_value(t, signal_peek(state, 0x0c8), edges)
	testing.expect_value(t, signal_peek(state, 0x0cc), edges - QUEUE_FETCH_EDGES)
	rises, last := queue_ticks(t, state, edges - QUEUE_FETCH_EDGES + 1)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, last, edges - QUEUE_FETCH_EDGES)
	testing.expect_value(t, queue_draw_byte(state, 40, 40), u8(0x77))

	// The page drawn before the flip is now the front page and kept its pixels.
	signal_reg(t, state, 0x0ac, 2)
	signal_ticks(state, SIGNAL_FIRST_VBLANK)
	testing.expect_value(t, queue_draw_byte(state, 40, 40), u8(0x11))
	testing.expect_value(t, queue_draw_byte(state, 44, 44), u8(0))
}

// BLIT_QUEUE_CONTROL bit 0 is one-shot (ruling B-R19): the queue that waits clears it, so a second
// queue write that does not set it again starts at once, on its own edge.
@(test)
queue_control_bit_is_one_shot :: proc(t: ^testing.T) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]
	edges := queue_fill_edges(40) + QUEUE_FETCH_EDGES
	first := [1]Descriptor{queue_fill(40, 40, 0x77)}
	queue_chain(t, state, first[:])
	signal_reg(t, state, QUEUE_CONTROL_REG, 1)
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	testing.expect_value(t, queue_status(state), u32(3))
	testing.expect_value(t, signal_peek(state, QUEUE_CONTROL_REG), u32(0))
	for _ in 0 ..< 300_000 {
		cpu.cons32_devices_tick(state)
		if queue_status(state) & 2 == 0 {
			break
		}
	}
	rises, last := queue_ticks(t, state, edges)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, queue_status(state), u32(1) << 16)

	second := [1]Descriptor{queue_fill(48, 40, 0x55)}
	queue_chain(t, state, second[:])
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	testing.expect_value(t, queue_status(state), u32(1))
	rises, last = queue_ticks(t, state, edges)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, last, edges)
	testing.expect_value(t, queue_draw_byte(state, 48, 40), u8(0x55))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
