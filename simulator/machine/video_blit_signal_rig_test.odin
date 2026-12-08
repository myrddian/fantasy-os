/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// The Blitter signalling rig, peripherals v10 (ADR 0030 §6). Addresses and edge counts are
// spelled out so that the tests state the contract independently of the bindings.
@(private)
SIGNAL_PENDING :: u32(0xf005a000)
@(private)
SIGNAL_ENABLE :: u32(0xf005a004)
@(private)
SIGNAL_ACK :: u32(0xf005a008)
@(private)
SIGNAL_BLIT :: u32(0x80)
@(private)
SIGNAL_DRAW :: u32(0xf0100000)
@(private)
SIGNAL_SCRATCH :: u32(0xf0260000)
@(private)
SIGNAL_DIRECT_640 :: u32(0xf0000000)
@(private)
SIGNAL_TILE :: u32(0xf0200000)
@(private)
SIGNAL_FIRST_VBLANK :: 266_667
// A 64 × 64 fill of the draw page: 32 + 8 × 64 + 2 × (64 × 32) edges.
@(private)
SIGNAL_FILL_EDGES :: u32(4640)
// A 64 × 64 copy from scratch with stride 64: twice the transfers of the fill.
@(private)
SIGNAL_COPY_EDGES :: u32(8736)
@(private)
SIGNAL_COLOR :: u32(0x21)

@(private)
signal_write :: proc(t: ^testing.T, devices: ^u8, address, value: u32, loc := #caller_location) {
	reply: u64
	if address >= cpu.GFX_BASE {
		reply = cpu.cons32_video_bus(devices, .Write, address, value, 15, 1)
	} else {
		reply = cpu.cons32_devices_bus(devices, .Write, address, value, 15)
	}
	testing.expect_value(t, reply, cpu.BUS_READY, loc)
}

@(private)
signal_read :: proc(devices: ^u8, address: u32) -> u64 {
	if address >= cpu.GFX_BASE {
		return cpu.cons32_video_bus(devices, .Read, address, 0, 15, 1)
	}
	return cpu.cons32_devices_bus(devices, .Read, address, 0, 15)
}

@(private)
signal_reg :: proc(t: ^testing.T, devices: ^u8, offset, value: u32, loc := #caller_location) {
	signal_write(t, devices, cpu.VIDEO_BASE + offset, value, loc)
}

@(private)
signal_peek :: proc(devices: ^u8, offset: u32) -> u32 {
	value: u32
	cpu.cons32_video_peek(devices, offset, &value)
	return value
}

@(private)
signal_ticks :: proc(devices: ^u8, count: u32) {
	for _ in 0..<count {
		cpu.cons32_devices_tick(devices)
	}
}

// Raster 1 in buffered mode, so that the window at SIGNAL_DRAW is its draw page.
@(private)
signal_buffered :: proc(t: ^testing.T, devices: ^u8) {
	signal_reg(t, devices, 0x0a4, 2)
	signal_ticks(devices, SIGNAL_FIRST_VBLANK)
}

// Sets a 64 × 64 operation into the draw page and writes START; it does not tick.
@(private)
signal_start :: proc(
	t: ^testing.T, devices: ^u8, operation: u32, source := SIGNAL_SCRATCH, stride := u32(64),
	loc := #caller_location,
) {
	signal_reg(t, devices, 0x0d0, source, loc)
	signal_reg(t, devices, 0x0d8, 0, loc)
	signal_reg(t, devices, 0x0e0, stride, loc)
	signal_reg(t, devices, 0x0d4, SIGNAL_DRAW, loc)
	signal_reg(t, devices, 0x0dc, 0, loc)
	signal_reg(t, devices, 0x0e4, 0, loc)
	signal_reg(t, devices, 0x0e8, 64 << 16 | 64, loc)
	signal_reg(t, devices, 0x0ec, SIGNAL_COLOR, loc)
	signal_reg(t, devices, 0x0c4, operation, loc)
	testing.expect_value(t, signal_peek(devices, 0x0c0) >> 4, u32(0), loc)
}

@(private)
signal_pending_blit :: proc(devices: ^u8) -> bool {
	return signal_read(devices, SIGNAL_PENDING) & u64(SIGNAL_BLIT) != 0
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
