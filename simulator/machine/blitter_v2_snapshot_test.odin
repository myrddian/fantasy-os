/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

// Snapshot v15 (spec/snapshots/format-v15.md) holds the Blitter v2 registers, the queue and the
// region table, and v14 files load with the reset state for all of them. Offsets are spelled out
// so that the tests state the format independently.
@(private = "file")
V14_DEVICE_BYTES :: 40_291_200
@(private = "file")
V15_DEVICE_BYTES :: 40_291_712
// Video words 41-59 hold BLIT_MODE, BLIT_END_XY and the queue; they are reserved in v14.
@(private = "file")
BLIT_V2_WORDS :: cpu.VIDEO_OFFSET + 4 * 41
// Video extension word 30 is the active command, whose bits 5:4 hold the admitted logic mode.
@(private = "file")
ACTIVE_COMMAND :: cpu.VIDEO_EXTENSION_OFFSET + 4 * 30
@(private = "file")
MODE_REG :: u32(0x100)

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

@(private)
two_machines :: proc(t: ^testing.T, system, fork: ^Machine) -> bool {
	if !testing.expect(t, init(system)) {
		return false
	}
	if !testing.expect(t, init(fork)) {
		destroy(system)
		return false
	}
	return true
}

// An XOR line of 200 pixels across row 600 of the draw page: 32 + 4 × 200 edges.
@(private = "file")
LINE_EDGES :: u32(832)

// An XOR line, a 16 × 8 expand of scratch bitmap rows at stride 2, and a fill.
@(private = "file")
mixed_queue :: proc(t: ^testing.T, devices: ^u8) {
	for row in 0 ..< u32(8) {
		signal_write(t, devices, SIGNAL_SCRATCH + 4 * row, 0xa5c3 + 0x1111 * row)
	}
	line := Descriptor{0, SIGNAL_DRAW, 0, 600 << 16 | 10, 0, 0, 0, 0x5a, 1, 600 << 16 | 209, 5, 0}
	expand := Descriptor{SIGNAL_SCRATCH, SIGNAL_DRAW, 0, 610 << 16 | 20, 4, 0, 8 << 16 | 16, 7, 9 << 8, 0, 4, 0}
	entries := [3]Descriptor{line, expand, queue_fill(40, 620, 3)}
	queue_chain(t, devices, entries[:])
}

// A snapshot taken while a queued XOR line is in flight, with BLIT_MODE rewritten since its
// admission, restores and finishes identically.
@(test)
snapshot_v15_mid_queue_replays :: proc(t: ^testing.T) {
	system, fork: Machine
	if !two_machines(t, &system, &fork) {
		return
	}
	defer destroy(&system)
	defer destroy(&fork)
	if !testing.expect(t, video_loop(&system)) {
		return
	}
	devices := &system.devices[0]
	signal_reg(t, devices, 0x0a4, 2)
	run_long(&system, SIGNAL_FIRST_VBLANK)
	mixed_queue(t, devices)
	signal_reg(t, devices, QUEUE_REG, queue_descriptor_at(0))
	run_long(&system, QUEUE_FETCH_EDGES + 300)
	testing.expect_value(t, signal_peek(devices, 0x0c8), LINE_EDGES + QUEUE_FETCH_EDGES)
	testing.expect(t, signal_peek(devices, 0x0cc) > 0)
	// A write during a blit is legal: the register need not equal the admitted mode.
	signal_reg(t, devices, MODE_REG, 2)
	testing.expect_value(t, system.devices[ACTIVE_COMMAND] >> 4 & 3, u8(1))

	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect_value(t, string(snapshot[:8]), "C32S\x12\x00\x00\x00")
	testing.expect_value(t, len(snapshot) - SNAPSHOT_ROM_END, V15_DEVICE_BYTES + 2560)
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}
	a := run_long(&system, 4000)
	b := run_long(&fork, 4000)
	testing.expect(t, a == b)
	testing.expect_value(t, queue_status(devices), u32(3) << 16)
	testing.expect(t, string(system.devices) == string(fork.devices))
	testing.expect_value(t, queue_draw_byte(devices, 209, 600), u8(0x5a))
	testing.expect_value(t, queue_draw_byte(devices, 20, 610), u8(7)) // Bit 7 of 0xc3.
	testing.expect_value(t, queue_draw_byte(devices, 22, 610), u8(9))
	testing.expect_value(t, queue_draw_byte(devices, 47, 627), u8(3))
}

// A v14 file of the same machine: header 14 and the device payload without the region table.
@(private = "file")
make_v14 :: proc(snapshot: []byte) -> []byte {
	return legacy_snapshot_fixture(snapshot, 14, V14_DEVICE_BYTES)
}

@(test)
v14_snapshot_loads_with_the_reset_region_table :: proc(t: ^testing.T) {
	system, fork: Machine
	if !two_machines(t, &system, &fork) {
		return
	}
	defer destroy(&system)
	defer destroy(&fork)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	v14 := make_v14(snapshot)
	defer delete(v14)
	testing.expect_value(t, len(v14) - LEGACY_ROM_END, V14_DEVICE_BYTES)

	// The fork's region table and Blitter v2 registers differ from reset until the file loads.
	fork_state := &fork.devices[0]
	signal_reg(t, fork_state, 0x204, 0)
	signal_reg(t, fork_state, 0x210, 5 << 16 | 5)
	signal_reg(t, fork_state, MODE_REG, 1)
	if !testing.expect(t, restore_snapshot(&fork, v14)) {
		return
	}
	testing.expect(t, string(fork.devices) == string(system.devices))
	testing.expect_value(t, signal_peek(fork_state, 0x204), u32(768 << 16 | 1024))
	testing.expect_value(t, signal_peek(fork_state, 0x210), u32(0))

	// v14 reserved video words 41-63, so a file that sets them was never valid.
	devices := v14[LEGACY_ROM_END:]
	for word in 0 ..< 23 {
		devices[BLIT_V2_WORDS + 4 * word] = 1
		testing.expectf(t, !restore_snapshot(&fork, v14), "v14 video word %d accepted", 41 + word)
		devices[BLIT_V2_WORDS + 4 * word] = 0
	}
	testing.expect(t, !restore_snapshot(&fork, v14[:len(v14) - 1]))
	testing.expect(t, restore_snapshot(&fork, v14))
}

// Saves a machine on the 100th edge of a 64 × 64 fill in `mode`, with BLIT_MODE back at 0.
@(private = "file")
save_mid_fill :: proc(t: ^testing.T, system: ^Machine, mode: u32, snapshot: []byte) {
	devices := &system.devices[0]
	signal_buffered(t, devices)
	signal_reg(t, devices, MODE_REG, mode)
	signal_start(t, devices, 2)
	signal_reg(t, devices, MODE_REG, 0)
	signal_ticks(devices, 100)
	testing.expect(t, save_snapshot(system, snapshot))
}

// v14 knew only replace mode: a v14 file whose active blit carries a logic mode is refused, and
// one in replace mode loads.
@(test)
v14_snapshot_refuses_an_active_logic_mode :: proc(t: ^testing.T) {
	system, fork: Machine
	if !two_machines(t, &system, &fork) {
		return
	}
	defer destroy(&system)
	defer destroy(&fork)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	save_mid_fill(t, &system, 1, snapshot)
	testing.expect(t, restore_snapshot(&fork, snapshot))
	v14 := make_v14(snapshot)
	defer delete(v14)
	testing.expect(t, !restore_snapshot(&fork, v14))

	cpu.cons32_devices_reset(&system.devices[0], system.ram_bytes)
	save_mid_fill(t, &system, 0, snapshot)
	replace := make_v14(snapshot)
	defer delete(replace)
	command, _ := endian.get_u32(replace[LEGACY_ROM_END + ACTIVE_COMMAND:][:4], .Little)
	testing.expect_value(t, command & 7, u32(2))
	testing.expect(t, restore_snapshot(&fork, replace))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
