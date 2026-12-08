/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// The Blitter queue rig, peripherals v11 (ADR 0031 §3). Register offsets, descriptor words and
// edge counts are spelled out so that the tests state the contract independently of the model.
@(private)
QUEUE_REG :: u32(0x108)
@(private)
QUEUE_CONTROL_REG :: u32(0x10c)
@(private)
QUEUE_STATUS_REG :: u32(0x110)
// The descriptor read: 24 16-bit transfers of 2 edges each.
@(private)
QUEUE_FETCH_EDGES :: u32(48)
// Descriptors live above the source tiles in scratch, 48 bytes apart.
@(private)
QUEUE_DESCRIPTORS :: SIGNAL_SCRATCH + 0x8000

@(private)
Descriptor :: [12]u32

@(private)
queue_descriptor_at :: proc(index: u32) -> u32 {
	return QUEUE_DESCRIPTORS + 48 * index
}

@(private)
queue_put :: proc(t: ^testing.T, state: ^u8, address: u32, d: Descriptor, loc := #caller_location) {
	for word, i in d {
		signal_write(t, state, address + 4 * u32(i), word, loc)
	}
}

// Writes the descriptors as one chain starting at descriptor 0.
@(private)
queue_chain :: proc(t: ^testing.T, state: ^u8, entries: []Descriptor, loc := #caller_location) {
	for entry, i in entries {
		d := entry
		last := i + 1 == len(entries)
		d[11] = last ? 0 : queue_descriptor_at(u32(i + 1))
		queue_put(t, state, queue_descriptor_at(u32(i)), d, loc)
	}
}

// An 8 × 8 copy from scratch tile `tile` (64 bytes, stride 8) to (x, y) of the draw page.
@(private)
queue_copy :: proc(tile, x, y: u32) -> Descriptor {
	return {SIGNAL_SCRATCH + 64 * tile, SIGNAL_DRAW, 0, y << 16 | x, 8, 0, 8 << 16 | 8, 0, 0, 0, 1, 0}
}

// An 8 × 8 fill of (x, y) on the draw page in `color`.
@(private)
queue_fill :: proc(x, y, color: u32) -> Descriptor {
	return {0, SIGNAL_DRAW, 0, y << 16 | x, 0, 0, 8 << 16 | 8, color, 0, 0, 2, 0}
}

// v5: 32 + 8 × 8 + 2 × T. The source is 8 rows of 4 transfers. The destination row has 4
// transfers, plus one for an odd start because the width is even.
@(private)
queue_copy_edges :: proc(x: u32) -> u32 {
	return 32 + 64 + 2 * (32 + 32 + 8 * (x & 1))
}

@(private)
queue_fill_edges :: proc(x: u32) -> u32 {
	return 32 + 64 + 2 * (32 + 8 * (x & 1))
}

@(private)
queue_tile_byte :: proc(tile, x, y: u32) -> u8 {
	return u8(tile * 31 + x * 5 + y * 11 + 1)
}

// Fills `count` 8 × 8 source tiles at the start of scratch.
@(private)
queue_tiles :: proc(t: ^testing.T, state: ^u8, count: u32) {
	for tile in 0 ..< count {
		for y in 0 ..< u32(8) {
			for x := u32(0); x < 8; x += 4 {
				word := u32(0)
				for lane in 0 ..< u32(4) {
					word |= u32(queue_tile_byte(tile, x + lane, y)) << (8 * lane)
				}
				signal_write(t, state, SIGNAL_SCRATCH + 64 * tile + 8 * y + x, word)
			}
		}
	}
}

@(private)
queue_status :: proc(state: ^u8) -> u32 {
	return signal_peek(state, QUEUE_STATUS_REG)
}

@(private)
queue_byte :: proc(state: ^u8, address: u32) -> u8 {
	word := u32(signal_read(state, address &~ 3))
	return u8(word >> (8 * (address & 3)))
}

@(private)
queue_draw_byte :: proc(state: ^u8, x, y: u32) -> u8 {
	return queue_byte(state, SIGNAL_DRAW + y * 1024 + x)
}

// Ticks `count` edges, acknowledging PENDING bit 7 each time it rises, and returns how often it
// rose and the 1-based tick of the last rise.
@(private)
queue_ticks :: proc(t: ^testing.T, state: ^u8, count: u32) -> (rises: u32, last: u32) {
	for tick in 1 ..= count {
		cpu.cons32_devices_tick(state)
		if signal_pending_blit(state) {
			rises += 1
			last = tick
			signal_write(t, state, SIGNAL_ACK, SIGNAL_BLIT)
		}
	}
	return
}

@(private)
queue_rig :: proc(t: ^testing.T) -> []byte {
	devices := make([]byte, cpu.DEVICE_BYTES)
	cpu.cons32_devices_reset(&devices[0], cpu.RAM_BYTES)
	signal_buffered(t, &devices[0])
	signal_write(t, &devices[0], SIGNAL_ACK, SIGNAL_BLIT)
	return devices
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
