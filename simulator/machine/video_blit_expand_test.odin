/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// The Blitter expand operation, peripherals v11 (ADR 0031 §2). Pixels come from a model written
// here, and BLIT_EDGES values are spelled out from the counting in mmio-v11.md.

@(private = "file")
MODE_REG :: u32(0x100)
@(private = "file")
FONT_RAM :: u32(0xf0059000)
@(private = "file")
EXPAND :: u32(4)

@(private = "file")
Expand :: struct {
	src, src_stride:  u32,
	dst, dst_xy:      u32,
	dst_stride:       u32,
	width, height:    u32,
	color:            u32,
}

// Writes the registers and START. Returns the START result and BLIT_EDGES, and retires the blit.
@(private = "file")
start_expand :: proc(t: ^testing.T, state: ^u8, e: Expand, loc := #caller_location) -> (u32, u32) {
	signal_reg(t, state, 0x0d0, e.src, loc)
	signal_reg(t, state, 0x0d8, 0, loc)
	signal_reg(t, state, 0x0e0, e.src_stride, loc)
	signal_reg(t, state, 0x0d4, e.dst, loc)
	signal_reg(t, state, 0x0dc, e.dst_xy, loc)
	signal_reg(t, state, 0x0e4, e.dst_stride, loc)
	signal_reg(t, state, 0x0e8, e.height << 16 | e.width, loc)
	signal_reg(t, state, 0x0ec, e.color, loc)
	signal_reg(t, state, 0x0c4, EXPAND, loc)
	result := signal_peek(state, 0x0c0) >> 4
	edges := signal_peek(state, 0x0c8)
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1), loc)
	signal_ticks(state, edges)
	return result, edges
}

@(private = "file")
page_byte :: proc(state: ^u8, x, y: u32) -> u8 {
	address := SIGNAL_DRAW + y * 1024 + x
	return u8(u32(signal_read(state, address &~ 3)) >> (8 * (address & 3)))
}

@(private = "file")
put_byte :: proc(t: ^testing.T, state: ^u8, address: u32, value: u8) {
	// Word writes keep to the signal rig's helpers: read the word, replace one lane, write back.
	word := u32(signal_read(state, address &~ 3))
	shift := 8 * (address & 3)
	word = word &~ (0xff << shift) | u32(value) << shift
	signal_write(t, state, address &~ 3, word)
}

// Copies the 16 Font RAM rows of glyph `g` to scratch at `base`, one byte per row, `stride` apart.
@(private = "file")
copy_glyph :: proc(t: ^testing.T, state: ^u8, g, base, stride: u32) {
	for row in 0 ..< u32(16) {
		put_byte(t, state, base + row * stride, u8(signal_read(state, FONT_RAM + 16 * g + row)))
	}
}

@(private = "file")
rig :: proc(t: ^testing.T) -> []byte {
	devices := make([]byte, cpu.DEVICE_BYTES)
	cpu.cons32_devices_reset(&devices[0], cpu.RAM_BYTES)
	signal_buffered(t, &devices[0])
	return devices
}

@(test)
expand_the_glyph_a_opaque :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	copy_glyph(t, state, 65, SIGNAL_SCRATCH, 4)
	signal_reg(t, state, MODE_REG, 1 << 8) // Background colour 1, opaque.
	e := Expand{SIGNAL_SCRATCH, 4, SIGNAL_DRAW, 5 << 16 | 3, 0, 8, 16, 15}
	result, edges := start_expand(t, state, e)
	testing.expect_value(t, result, u32(0))
	// Source: 16 transfers. Destination at an odd offset: 16 rows of 5 transfers.
	testing.expect_value(t, edges, u32(32 + 8 * 16 + 2 * (16 + 80)))
	any_set, any_clear := false, false
	for y in 0 ..< u32(16) {
		bits := u8(signal_read(state, FONT_RAM + 16 * 65 + y))
		for x in 0 ..< u32(8) {
			set := bits & (0x80 >> x) != 0
			testing.expect_value(t, page_byte(state, 3 + x, 5 + y), set ? u8(15) : u8(1))
			any_set ||= set
			any_clear ||= !set
		}
		testing.expect_value(t, page_byte(state, 2, 5 + y), u8(0))
		testing.expect_value(t, page_byte(state, 11, 5 + y), u8(0))
	}
	testing.expect(t, any_set && any_clear)
}

@(test)
expand_transparent_background_keeps_the_page :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	copy_glyph(t, state, 65, SIGNAL_SCRATCH, 4)
	for y in 0 ..< u32(16) {
		for x in 0 ..< u32(8) {
			put_byte(t, state, SIGNAL_DRAW + (5 + y) * 1024 + 3 + x, u8(0x40 + x + y))
		}
	}
	signal_reg(t, state, MODE_REG, 1 << 16 | 9 << 8) // Transparent: the background 9 is unused.
	result, _ := start_expand(t, state, Expand{SIGNAL_SCRATCH, 4, SIGNAL_DRAW, 5 << 16 | 3, 0, 8, 16, 15})
	testing.expect_value(t, result, u32(0))
	for y in 0 ..< u32(16) {
		bits := u8(signal_read(state, FONT_RAM + 16 * 65 + y))
		for x in 0 ..< u32(8) {
			expected := bits & (0x80 >> x) != 0 ? u8(15) : u8(0x40 + x + y)
			testing.expect_value(t, page_byte(state, 3 + x, 5 + y), expected)
		}
	}
}

@(test)
expand_narrow_width_reads_two_bytes_per_row :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	// Stride 8, two data bytes per row and sentinels in the rest that no pixel may use.
	for y in 0 ..< u32(8) {
		put_byte(t, state, SIGNAL_SCRATCH + y * 8, u8(0xa5 ~ y))
		put_byte(t, state, SIGNAL_SCRATCH + y * 8 + 1, u8(0x3c + y))
		put_byte(t, state, SIGNAL_SCRATCH + y * 8 + 2, 0xff)
	}
	signal_reg(t, state, MODE_REG, 0x2 << 8)
	// Destination offset (4, 1) of the page is odd with stride 1024: 7 transfers a row.
	// 8 source transfers + 56 destination transfers.
	result, edges := start_expand(t, state, Expand{SIGNAL_SCRATCH, 8, SIGNAL_DRAW, 1 << 16 | 3, 0, 13, 8, 7})
	testing.expect_value(t, result, u32(0))
	testing.expect_value(t, edges, u32(32 + 8 * 8 + 2 * 64))
	for y in 0 ..< u32(8) {
		for x in 0 ..< u32(13) {
			byte := u8(0xa5 ~ y)
			if x >= 8 {
				byte = u8(0x3c + y)
			}
			set := byte & (0x80 >> (x & 7)) != 0
			testing.expect_value(t, page_byte(state, 3 + x, 1 + y), set ? u8(7) : u8(2))
		}
		testing.expect_value(t, page_byte(state, 3 + 13, 1 + y), u8(0))
	}
}

@(test)
expand_edges_follow_the_counting :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	e := Expand{SIGNAL_SCRATCH, 8, SIGNAL_DRAW, 0, 0, 64, 64, 1}
	_, replace := start_expand(t, state, e)
	testing.expect_value(t, replace, u32(5152))
	signal_reg(t, state, MODE_REG, 1)
	_, xor := start_expand(t, state, e)
	testing.expect_value(t, xor, u32(9248))
}

@(test)
expand_applies_the_logic_stage :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	put_byte(t, state, SIGNAL_SCRATCH, 0b1010_0000)
	for x in 0 ..< u32(8) {
		put_byte(t, state, SIGNAL_DRAW + x, 0x55)
	}
	// XOR: set bits write 0x0f, clear bits write the background 0x30, both through the stage.
	signal_reg(t, state, MODE_REG, 0x30 << 8 | 1)
	start_expand(t, state, Expand{SIGNAL_SCRATCH, 1, SIGNAL_DRAW, 0, 0, 8, 1, 0x0f})
	for x in 0 ..< u32(8) {
		incoming := u8(0b1010_0000) & (0x80 >> x) != 0 ? u8(0x0f) : u8(0x30)
		testing.expect_value(t, page_byte(state, x, 0), 0x55 ~ incoming)
	}
	// A transparent clear bit does not reach the stage even in XOR mode.
	signal_reg(t, state, MODE_REG, 1 << 16 | 1)
	start_expand(t, state, Expand{SIGNAL_SCRATCH, 1, SIGNAL_DRAW, 0, 0, 8, 1, 0x0f})
	for x in 0 ..< u32(8) {
		set := u8(0b1010_0000) & (0x80 >> x) != 0
		before := 0x55 ~ (set ? u8(0x0f) : u8(0x30))
		testing.expect_value(t, page_byte(state, x, 0), set ? before ~ 0x0f : before)
	}
}

@(test)
expand_clips_the_destination_and_advances_the_source :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	for y in 0 ..< u32(2) {
		put_byte(t, state, SIGNAL_SCRATCH + y * 8, u8(0x96 + y))
		put_byte(t, state, SIGNAL_SCRATCH + y * 8 + 1, u8(0x6d ~ y))
	}
	signal_reg(t, state, MODE_REG, 0x20 << 8)
	// Eleven columns clip off the left, so the source starts at byte 1 and bit 3 of the row.
	// The retained width is 5: B = ceil((3 + 5) / 8) = 1 byte at an odd offset, 1 transfer a row,
	// and 3 destination transfers a row. T = 2 + 6, so edges = 32 + 16 + 16.
	xy := u32(0xfff5) // X = -11
	_, edges := start_expand(t, state, Expand{SIGNAL_SCRATCH, 8, SIGNAL_DRAW, xy, 0, 16, 2, 3})
	testing.expect_value(t, edges, u32(64))
	for y in 0 ..< u32(2) {
		row := [2]u8{u8(0x96 + y), u8(0x6d ~ y)}
		for x in 0 ..< u32(5) {
			column := 11 + x
			set := row[column >> 3] & (0x80 >> (column & 7)) != 0
			testing.expect_value(t, page_byte(state, x, y), set ? u8(3) : u8(0x20))
		}
		testing.expect_value(t, page_byte(state, 5, y), u8(0))
	}
}

@(test)
expand_refuses_bad_operands :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	// A framebuffer source is not a raw operand.
	result, _ := start_expand(t, state, Expand{SIGNAL_DRAW, 0, SIGNAL_SCRATCH, 0, 8, 8, 1, 1})
	testing.expect_value(t, result, u32(3))
	// A direct framebuffer is not either.
	result, _ = start_expand(t, state, Expand{SIGNAL_DIRECT_640, 0, SIGNAL_SCRATCH, 0, 8, 8, 1, 1})
	testing.expect_value(t, result, u32(3))
	// A stride under ceil(W / 8) bytes is a bad format.
	result, _ = start_expand(t, state, Expand{SIGNAL_SCRATCH, 1, SIGNAL_DRAW, 0, 0, 9, 1, 1})
	testing.expect_value(t, result, u32(4))
	// Same surface with intersecting intervals and equal strides, which v5 would accept for a
	// copy, is refused for expand.
	result, _ = start_expand(t, state, Expand{SIGNAL_SCRATCH, 16, SIGNAL_SCRATCH + 8, 0, 16, 8, 2, 1})
	testing.expect_value(t, result, u32(5))
	// Disjoint intervals on one surface are accepted.
	result, _ = start_expand(t, state, Expand{SIGNAL_SCRATCH, 1, SIGNAL_SCRATCH + 4096, 0, 8, 8, 1, 1})
	testing.expect_value(t, result, u32(0))
	// START 6 is refused: 5 is the line operation.
	address := u32(cpu.VIDEO_BASE + 0x0c4)
	reply := cpu.cons32_devices_bus_profile(state, .Write, address, 6, 15, cpu.BUS_PROFILE_V5_1)
	testing.expect(t, reply & cpu.BUS_REFUSED != 0)
}

// Ruling B-R6 where the source byte count grows: seven columns clip off the left of a 9-pixel
// row, so s = 7 and W' = 2, and the retained source is B = ceil((7 + 2) / 8) = 2 bytes, bit 0 of
// the first and bit 7 of the second. At odd offset 1 those take 2 transfers, where ceil(W' / 8)
// = 1 byte would take 1. The destination row is 1 transfer, so edges = 32 + 8 + 2 × (2 + 1).
@(test)
expand_left_clip_of_seven_reads_two_source_bytes :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	put_byte(t, state, SIGNAL_SCRATCH + 1, 0x01)
	put_byte(t, state, SIGNAL_SCRATCH + 2, 0x7f)
	signal_reg(t, state, MODE_REG, 0x20 << 8)
	xy := u32(0xfff9) // X = -7
	result, edges := start_expand(t, state, Expand{SIGNAL_SCRATCH + 1, 2, SIGNAL_DRAW, xy, 0, 9, 1, 3})
	testing.expect_value(t, result, u32(0))
	testing.expect_value(t, edges, u32(46))
	testing.expect_value(t, page_byte(state, 0, 0), u8(3))
	testing.expect_value(t, page_byte(state, 1, 0), u8(0x20))
	testing.expect_value(t, page_byte(state, 2, 0), u8(0))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
