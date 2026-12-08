/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

// The descriptor fetch schedule, peripherals v11 (ruling B-R2'): fetch edge k of a descriptor
// reads half (k - 1) / 2 in the tick of each odd k, so a CPU write to a half counts only if its
// bus transaction is on that half's read edge or earlier.

@(private = "file")
FIRST :: u32(32 + 64 + 2 * 32 + 48) // An 8 × 8 fill at an even x, with its fetch.

// Two fills, then a write of entry 1's DST_XY (word 3: X is half 6, read on fetch edge 13, and
// Y half 7, read on fetch edge 15) on the bus of fetch edge `edge`. Returns the drawn origin.
@(private = "file")
retarget :: proc(t: ^testing.T, edge: u32) -> (x, y: u32) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]
	entries := [2]Descriptor{queue_fill(0, 500, 1), queue_fill(100, 500, 2)}
	queue_chain(t, state, entries[:])
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	signal_ticks(state, FIRST + edge)
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	signal_write(t, state, queue_descriptor_at(1) + 12, 200 << 16 | 300)
	signal_ticks(state, 2 * FIRST)
	testing.expect_value(t, queue_status(state), u32(2) << 16)
	for candidate in ([?][2]u32{{300, 200}, {100, 200}, {100, 500}}) {
		if queue_draw_byte(state, candidate.x + 7, candidate.y + 7) == 2 {
			return candidate.x, candidate.y
		}
	}
	return 0, 0
}

@(test)
queue_reads_each_half_on_its_own_edge :: proc(t: ^testing.T) {
	// Both halves are written in time on the X read edge itself, bus before tick.
	x, y := retarget(t, 13)
	testing.expect_value(t, [2]u32{x, y}, [2]u32{300, 200})
	// Between the two reads, X is already taken and Y is not.
	x, y = retarget(t, 14)
	testing.expect_value(t, [2]u32{x, y}, [2]u32{100, 200})
	x, y = retarget(t, 15)
	testing.expect_value(t, [2]u32{x, y}, [2]u32{100, 200})
	// After the Y read edge, the write is too late for this entry.
	x, y = retarget(t, 16)
	testing.expect_value(t, [2]u32{x, y}, [2]u32{100, 500})
}

// A release during a fetch abandons it and ends the queue at once.
@(test)
queue_release_during_a_fetch :: proc(t: ^testing.T) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]
	entries := [2]Descriptor{queue_fill(0, 500, 1), queue_fill(100, 500, 2)}
	queue_chain(t, state, entries[:])
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	signal_ticks(state, FIRST + 30)
	signal_reg(t, state, 0x0b0, 1)
	testing.expect(t, signal_pending_blit(state))
	testing.expect_value(t, queue_status(state), u32(1) << 16)
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	signal_ticks(state, 2 * FIRST)
	testing.expect_value(t, queue_draw_byte(state, 100, 500), u8(0))
}

@(private = "file")
run_long :: proc(system: ^Machine, clocks: u32) -> Run_Result {
	result: Run_Result
	for left := clocks; left > 0; {
		step := min(left, MAX_CLOCKS)
		result, _ = run_clocks(system, step)
		left -= step
	}
	return result
}

// A snapshot taken in the middle of a descriptor fetch restores and finishes identically, and
// state validation rejects fetch progress and unread buffer halves that cannot occur.
@(test)
snapshot_mid_fetch_queue_replays :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	if !testing.expect(t, video_loop(&system)) {
		return
	}
	devices := &system.devices[0]
	signal_reg(t, devices, 0x0a4, 2)
	run_long(&system, SIGNAL_FIRST_VBLANK)
	queue_tiles(t, devices, 3)
	entries := [3]Descriptor{queue_copy(0, 10, 10), queue_copy(1, 11, 10), queue_copy(2, 12, 10)}
	queue_chain(t, devices, entries[:])
	signal_reg(t, devices, QUEUE_REG, queue_descriptor_at(0))
	first := queue_copy_edges(10) + QUEUE_FETCH_EDGES
	run_long(&system, first + 20)
	testing.expect_value(t, signal_peek(devices, 0x0cc), u32(0))
	testing.expect_value(t, queue_status(devices), u32(1) << 16 | 1)

	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	video := SNAPSHOT_ROM_END + cpu.VIDEO_OFFSET
	for bad in ([?][2]u32{{47, 48}, {59, 1}, {48 + 5, 0x10000}}) {
		field := snapshot[video + 4 * int(bad[0]):][:4]
		saved, _ := endian.get_u32(field, .Little)
		endian.put_u32(field, .Little, bad[1])
		testing.expectf(t, !restore_snapshot(&fork, snapshot), "accepted video word %d = %x", bad[0], bad[1])
		endian.put_u32(field, .Little, saved)
	}
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}

	rest := queue_copy_edges(11) + queue_copy_edges(12) + 2 * QUEUE_FETCH_EDGES - 20
	a := run_long(&system, rest)
	b := run_long(&fork, rest)
	testing.expect(t, a == b)
	testing.expect_value(t, queue_status(devices), u32(3) << 16)
	testing.expect(t, string(system.devices) == string(fork.devices))
	testing.expect_value(t, queue_draw_byte(devices, 12 + 7, 17), queue_tile_byte(2, 7, 7))
}


// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
