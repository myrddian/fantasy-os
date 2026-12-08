/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// Busy queue writes and cancelling, peripherals v11 (ADR 0031 §3).

@(private = "file")
five_fills :: proc(t: ^testing.T, state: ^u8) -> u32 {
	entries: [5]Descriptor
	for i in 0 ..< u32(5) {
		entries[i] = queue_fill(16 * i, 300, 0x50 + i)
	}
	queue_chain(t, state, entries[:])
	return queue_fill_edges(0) + QUEUE_FETCH_EDGES
}

// A BLIT_QUEUE write while the Blitter is busy records result 1 and starts nothing.
@(test)
queue_write_while_busy_records_result_1 :: proc(t: ^testing.T) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]
	entry := five_fills(t, state)
	signal_start(t, state, 2)
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	testing.expect_value(t, queue_status(state), u32(1) << 4)
	testing.expect_value(t, signal_peek(state, QUEUE_REG), u32(0))
	rises, _ := queue_ticks(t, state, SIGNAL_FILL_EDGES + 5 * entry)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, queue_draw_byte(state, 0, 300), u8(0))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))

	// A second write while a queue runs leaves that queue running and reports 1.
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	testing.expect_value(t, queue_status(state), u32(1))
	queue_ticks(t, state, entry + 10)
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(2))
	testing.expect_value(t, queue_status(state), u32(1) << 16 | 1 << 4 | 1)
	testing.expect_value(t, signal_peek(state, QUEUE_REG), queue_descriptor_at(0))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	rises, _ = queue_ticks(t, state, 4 * entry)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, queue_status(state), u32(5) << 16)
	testing.expect_value(t, queue_draw_byte(state, 64, 300), u8(0x54))

	// Addresses that are not descriptor addresses are refused and change nothing.
	strict :: proc(state: ^u8, offset, value: u32, lanes := u32(15)) -> u64 {
		address := cpu.VIDEO_BASE + offset
		return cpu.cons32_devices_bus_profile(state, .Write, address, value, lanes, cpu.BUS_PROFILE_V5_1)
	}
	refusal :: proc(reason: u64) -> u64 {
		return cpu.BUS_READY | cpu.BUS_REFUSED | reason << cpu.BUS_REFUSAL_SHIFT
	}
	for value in ([?]u32{0, SIGNAL_SCRATCH + 2, SIGNAL_SCRATCH + 0x3ffd4, SIGNAL_DRAW, 0xf0300000}) {
		testing.expect_value(t, strict(state, QUEUE_REG, value), refusal(3))
	}
	testing.expect_value(t, strict(state, QUEUE_CONTROL_REG, 2), refusal(3))
	testing.expect_value(t, strict(state, QUEUE_STATUS_REG, 0), refusal(1))
	testing.expect_value(t, strict(state, QUEUE_REG, queue_descriptor_at(0), 3), refusal(2))
	testing.expect_value(t, strict(state, QUEUE_CONTROL_REG, 1, 3), refusal(2))
	testing.expect_value(t, queue_status(state), u32(5) << 16)
	testing.expect_value(t, signal_peek(state, 0x0c0) & 1, u32(0))
}

// GRAPHICS_RELEASE during entry 3 lets entry 3 retire on its schedule and starts no entry 4
// (Review Focus 2). The interrupt rises once, when entry 3 retires.
@(test)
queue_release_lets_the_running_entry_retire :: proc(t: ^testing.T) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]
	entry := five_fills(t, state)
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	queue_ticks(t, state, 2 * entry + 50)
	testing.expect_value(t, signal_peek(state, 0x0cc), entry - 50)
	signal_reg(t, state, 0x0b0, 1)
	testing.expect_value(t, queue_status(state), u32(2) << 16 | 4 | 1)
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	rises, _ := queue_ticks(t, state, entry - 51)
	testing.expect_value(t, rises, u32(0))
	testing.expect_value(t, signal_peek(state, 0x0c0) & 1, u32(1))
	rises, _ = queue_ticks(t, state, 1)
	testing.expect_value(t, rises, u32(1))
	testing.expect_value(t, queue_status(state), u32(3) << 16)
	rises, _ = queue_ticks(t, state, 5 * entry)
	testing.expect_value(t, rises, u32(0))
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	testing.expect_value(t, queue_draw_byte(state, 32, 300), u8(0x52))
	testing.expect_value(t, queue_draw_byte(state, 48, 300), u8(0))
}

// A release between entries, or of a waiting queue, ends the queue on its bus transaction.
@(test)
queue_release_between_entries_or_while_waiting :: proc(t: ^testing.T) {
	devices := queue_rig(t)
	defer delete(devices)
	state := &devices[0]
	entry := five_fills(t, state)
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(0))
	queue_ticks(t, state, entry)
	// Entry 1 has retired and entry 2 is due on the next tick.
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	testing.expect_value(t, signal_peek(state, 0x0c0) & 1, u32(1))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))
	signal_reg(t, state, 0x0b0, 1)
	testing.expect(t, signal_pending_blit(state))
	signal_write(t, state, SIGNAL_ACK, SIGNAL_BLIT)
	testing.expect_value(t, queue_status(state), u32(1) << 16)
	rises, _ := queue_ticks(t, state, 2 * entry)
	testing.expect_value(t, rises, u32(0))
	testing.expect_value(t, queue_draw_byte(state, 16, 300), u8(0))

	signal_reg(t, state, 0x0a4, 2)
	signal_ticks(state, SIGNAL_FIRST_VBLANK)
	signal_reg(t, state, QUEUE_CONTROL_REG, 1)
	signal_reg(t, state, QUEUE_REG, queue_descriptor_at(1))
	testing.expect_value(t, queue_status(state), u32(3))
	signal_reg(t, state, 0x0b0, 1)
	testing.expect(t, signal_pending_blit(state))
	testing.expect_value(t, queue_status(state), u32(0))
	signal_ticks(state, SIGNAL_FIRST_VBLANK)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	// Entry 1 (x 16) never ran on either page.
	pixel := u32(300 * 1024 + 16)
	testing.expect_value(t, devices[cpu.RASTER_1024_PAGE0_OFFSET + pixel], u8(0))
	testing.expect_value(t, devices[cpu.RASTER_1024_PAGE1_OFFSET + pixel], u8(0))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
