/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

@(private = "file")
FLIP_EDGE :: 533_334

@(private = "file")
FILL_EDGES :: 56 // W=2, H=2, two odd-start writes per row.

@(private = "file")
expect_snapshot_register :: proc(t: ^testing.T, system: ^Machine, offset, expected: u32) {
	value, ok := video_peek(system, offset)
	testing.expect(t, ok)
	testing.expect_value(t, value, expected)
}

@(private = "file")
arm_snapshot_fill :: proc(t: ^testing.T, system: ^Machine, gap: u32) -> bool {
	if !testing.expect(t, video_loop(system)) {
		return false
	}
	devices := &system.devices[0]
	// Active display Copper changes palette index 3 to red on row 1.
	bank: u32 = cpu.COPPER_BANK_BASE + 2 * cpu.COPPER_BANK_BYTES
	for data, i in ([?]u32{0x80040c01, 0xff0000}) {
		reply := cpu.cons32_video_bus(devices, .Write, bank + 4 * u32(i), data, 15, 1)
		testing.expect_value(t, reply, cpu.BUS_READY)
	}
	for reg in ([?][2]u32{{0x09c, 1}, {0x0a4, 1}}) {
		reply := cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + reg[0], reg[1], 15)
		testing.expect_value(t, reply, cpu.BUS_READY)
	}
	// Put START on the edge that retires FILL_EDGES clocks before or at the second blank.
	setup := run(system, FLIP_EDGE - FILL_EDGES - gap, false)
	if !testing.expect_value(t, setup.state.clocks, u64(FLIP_EDGE - FILL_EDGES - gap)) {
		return false
	}
	for reg in ([?][2]u32{
		{0x0d4, 0xf0000000}, {0x0dc, 1}, {0x0e8, 0x00020002}, {0x0ec, 3},
		{0x0c4, 2}, {0x0ac, 1},
	}) {
		reply := cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + reg[0], reg[1], 15)
		testing.expect_value(t, reply, cpu.BUS_READY)
	}
	expect_snapshot_register(t, system, 0x0c8, FILL_EDGES)
	expect_snapshot_register(t, system, 0x0a8, 0x101) // Active, front page 0, flip pending.
	return true
}

@(private = "file")
reject_snapshot_mutation :: proc(t: ^testing.T, fork: ^Machine, snapshot: []byte) {
	before, after := make([]byte, SNAPSHOT_SIZE), make([]byte, SNAPSHOT_SIZE)
	defer delete(before)
	defer delete(after)
	testing.expect(t, save_snapshot(fork, before))
	// Surface 2 names the currently visible page 0. A busy blit must name the draw page.
	active_destination := SNAPSHOT_ROM_END + cpu.VIDEO_EXTENSION_OFFSET + 4 * 24
	field := snapshot[active_destination:][:4]
	saved_destination, _ := endian.get_u32(field, .Little)
	endian.put_u32(field, .Little, 2)
	testing.expect(t, !restore_snapshot(fork, snapshot), "busy Blitter accepted a visible destination")
	endian.put_u32(field, .Little, saved_destination)

	// A display move with target 0x300 would index beyond the compositor's palettes.
	display_bank := SNAPSHOT_ROM_END + cpu.COPPER_BANK_OFFSET + 2 * cpu.COPPER_BANK_BYTES
	field = snapshot[display_bank:][:4]
	saved_move, _ := endian.get_u32(field, .Little)
	endian.put_u32(field, .Little, 0x800c0001)
	testing.expect(t, !restore_snapshot(fork, snapshot), "active display Copper accepted a malformed bank")
	endian.put_u32(field, .Little, saved_move)
	testing.expect(t, save_snapshot(fork, after))
	testing.expect(t, string(before) == string(after), "failed restores changed live machine bytes")
}

@(private = "file")
expect_snapshot_flip :: proc(t: ^testing.T, system, fork: ^Machine) {
	a, ok_a := run_vblanks(system, 1)
	b := scalar_budget(fork, u32(FLIP_EDGE - inspect(fork).clocks))
	testing.expect(t, ok_a)
	testing.expect(t, a == b)
	testing.expect_value(t, a.state.clocks, FLIP_EDGE)
	expect_snapshot_register(t, system, 0x0c0, 0)
	expect_snapshot_register(t, system, 0x0a8, 0x11)
	expect_snapshot_register(t, system, 0x0b4, 1)
	rgb_a, rgb_b := make([]byte, RGB_BYTES), make([]byte, RGB_BYTES)
	defer delete(rgb_a)
	defer delete(rgb_b)
	testing.expect(t, frame_rgb(system, rgb_a) && frame_rgb(fork, rgb_b))
	testing.expect(t, string(rgb_a) == string(rgb_b))
	testing.expect_value(t, string(rgb_a[:9]), "\x00\x00\x00\x00\x00\xff\x00\x00\xff")
	row_1 := 3 * SCREEN_WIDTH
	testing.expect_value(t, string(rgb_a[row_1:][:9]), "\x00\x00\x00\xff\x00\x00\xff\x00\x00")
	testing.expect(t, string(system.devices) == string(fork.devices))
}

@(test)
snapshot_busy_blitter_replays_on_publication_edge :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	if !arm_snapshot_fill(t, &system, 0) {
		return
	}
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	_, _ = run_clocks(&system, 1)
	expect_snapshot_register(t, &system, 0x0cc, FILL_EDGES - 1)
	testing.expect(t, save_snapshot(&system, snapshot))
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}
	first_a, _ := run_clocks(&system, 6)
	first_b, _ := run_clocks(&fork, 6)
	testing.expect(t, first_a == first_b)
	expect_snapshot_register(t, &system, 0x0cc, FILL_EDGES - 7)
	testing.expect(t, save_snapshot(&system, snapshot))
	reject_snapshot_mutation(t, &fork, snapshot)
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}

	a, _ := run_clocks(&system, FILL_EDGES - 8)
	b, _ := run_clocks(&fork, FILL_EDGES - 8)
	testing.expect(t, a == b)
	testing.expect_value(t, a.state.clocks, FLIP_EDGE - 1)
	expect_snapshot_register(t, &system, 0x0cc, 1)
	expect_snapshot_register(t, &system, 0x0b4, 0)
	expect_snapshot_flip(t, &system, &fork)
}

@(test)
snapshot_completed_blitter_preserves_pending_flip :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	if !arm_snapshot_fill(t, &system, 23) {
		return
	}
	retired, _ := run_clocks(&system, FILL_EDGES)
	testing.expect_value(t, retired.state.clocks, FLIP_EDGE - 23)
	expect_snapshot_register(t, &system, 0x0cc, 0)
	expect_snapshot_register(t, &system, 0x0a8, 0x101)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	if testing.expect(t, restore_snapshot(&fork, snapshot)) {
		expect_snapshot_flip(t, &system, &fork)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
