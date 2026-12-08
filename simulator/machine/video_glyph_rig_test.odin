/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// The glyph plane test rig, peripherals v10 (ADR 0030 §1–§3). Addresses are spelled out so that
// the tests state the contract independently of the bindings.
@(private)
GLYPH_MAP :: u32(0xf02a0000)
@(private)
GLYPH_RAM :: u32(0xf02b0000)
@(private)
GLYPH_CONTROL :: u32(0x0f0)
@(private)
GLYPH_FONT :: u32(0x0f4)
@(private)
GLYPH_ORIGIN :: u32(0x0f8)
@(private)
HIRES_WINDOW :: u32(0xf0100000)
@(private)
RASTER_INDEX :: u32(200)

@(private)
Glyph_Rig :: struct {
	devices: []byte,
	rgb:     []byte,
}

@(private)
glyph_rig_make :: proc() -> Glyph_Rig {
	rig := Glyph_Rig {
		devices = make([]byte, cpu.DEVICE_BYTES),
		rgb     = make([]byte, 3 * cpu.HIRES_BYTES),
	}
	cpu.cons32_devices_reset(&rig.devices[0], cpu.RAM_BYTES)
	return rig
}

@(private)
glyph_rig_destroy :: proc(rig: ^Glyph_Rig) {
	delete(rig.devices)
	delete(rig.rgb)
}

@(private)
glyph_reg :: proc(t: ^testing.T, rig: ^Glyph_Rig, offset, value: u32) {
	reply := cpu.cons32_devices_bus(&rig.devices[0], .Write, cpu.VIDEO_BASE + offset, value, 15)
	testing.expect_value(t, reply, cpu.BUS_READY)
}

@(private)
glyph_gfx_word :: proc(t: ^testing.T, rig: ^Glyph_Rig, address, value: u32) {
	reply := cpu.cons32_video_bus(&rig.devices[0], .Write, address, value, 15, 1)
	testing.expect_value(t, reply, cpu.BUS_READY)
}

@(private)
glyph_cell :: proc(t: ^testing.T, rig: ^Glyph_Rig, cx, cy, glyph, fg, bg: u32, transparent := false) {
	value := glyph | fg << 12 | bg << 20 | (transparent ? 1 << 28 : 0)
	glyph_gfx_word(t, rig, GLYPH_MAP + 512 * cy + 4 * cx, value)
}

// Writes glyph RAM from byte offset `first`, which must be word aligned.
@(private)
glyph_bytes :: proc(t: ^testing.T, rig: ^Glyph_Rig, first: u32, bytes: []u8) {
	for index := 0; index < len(bytes); index += 4 {
		word: u32
		for lane in 0..<4 {
			word |= u32(bytes[index + lane]) << u32(8 * lane)
		}
		glyph_gfx_word(t, rig, GLYPH_RAM + first + u32(index), word)
	}
}

// Fills raster 1 pixels [x, x + 8) on rows [y, y + rows) with RASTER_INDEX. x is word aligned.
@(private)
glyph_raster_fill :: proc(t: ^testing.T, rig: ^Glyph_Rig, x, y, rows: u32) {
	for row in y..<y + rows {
		for word in 0..<u32(2) {
			glyph_gfx_word(t, rig, HIRES_WINDOW + 1024 * row + x + 4 * word, 0xc8c8c8c8)
		}
	}
}

@(private)
glyph_peek :: proc(rig: ^Glyph_Rig, offset: u32) -> u32 {
	value: u32
	cpu.cons32_video_peek(&rig.devices[0], offset, &value)
	return value
}

@(private)
glyph_vblank :: proc(rig: ^Glyph_Rig) {
	frame := glyph_peek(rig, 0x008)
	for _ in 0..<300_000 {
		cpu.cons32_devices_tick(&rig.devices[0])
		if glyph_peek(rig, 0x008) != frame {
			return
		}
	}
}

@(private)
glyph_compose :: proc(t: ^testing.T, rig: ^Glyph_Rig) -> bool {
	width, height: u32
	ok := cpu.cons32_video_compose(&rig.devices[0], &rig.rgb[0], u32(len(rig.rgb)), &width, &height)
	return testing.expect_value(t, ok, u32(1))
}

@(private)
glyph_pixel :: proc(rig: ^Glyph_Rig, x, y: u32) -> [3]u8 {
	at := 3 * (1024 * y + x)
	return {rig.rgb[at], rig.rgb[at + 1], rig.rgb[at + 2]}
}

@(private)
glyph_palette :: proc(rig: ^Glyph_Rig, index: u32) -> [3]u8 {
	at := cpu.PALETTE_OFFSET + 4 * int(index)
	return {rig.devices[at + 2], rig.devices[at + 1], rig.devices[at]}
}

@(private)
glyph_font_row :: proc(rig: ^Glyph_Rig, glyph, row: u32) -> u8 {
	return rig.devices[cpu.FONT_OFFSET + int(16 * glyph + row)]
}

// Expects an 8-pixel row at (x, y) to show `bits` in colour 15, clear bits as `clear`.
@(private)
glyph_expect_row :: proc(t: ^testing.T, rig: ^Glyph_Rig, x, y: u32, bits: u8, clear: [3]u8) {
	for column in 0..<u32(8) {
		set := bits & (0x80 >> column) != 0
		testing.expect_value(t, glyph_pixel(rig, x + column, y), set ? glyph_palette(rig, 15) : clear)
	}
}

@(private)
glyph_hires :: proc(t: ^testing.T, rig: ^Glyph_Rig, control: u32) {
	glyph_reg(t, rig, 0x010, 1)
	glyph_reg(t, rig, GLYPH_CONTROL, control)
}


// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
