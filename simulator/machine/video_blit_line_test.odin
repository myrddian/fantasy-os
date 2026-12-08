/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// The Blitter line operation, peripherals v11 (ADR 0031 §2). The expected pixels come from the
// closed form in mmio-v11.md (nearest pixel per major-axis step, exact halves toward +x and +y),
// written here independently of the hardware's error-term stepper.

@(private = "file")
MODE_REG :: u32(0x100)
@(private = "file")
END_REG :: u32(0x104)
@(private = "file")
LINE :: u32(5)

@(private = "file")
Point :: struct {
	x, y: i32,
}

@(private = "file")
xy :: proc(p: Point) -> u32 {
	return u32(u16(i16(p.y))) << 16 | u32(u16(i16(p.x)))
}

@(private = "file")
floor_div :: proc(a, b: i64) -> i64 {
	q := a / b
	if a % b != 0 && a < 0 {
		q -= 1
	}
	return q
}

// The k-th minor offset: the nearest integer to i × minor / major, halves toward the + direction.
@(private = "file")
nearest :: proc(i, minor, major: i64, positive: bool) -> i64 {
	if positive {
		return floor_div(2 * i * minor + major, 2 * major)
	}
	return -floor_div(-(2 * i * minor - major), 2 * major)
}

// The unclipped line of the spec, in step order from `a` to `b`.
@(private = "file")
reference :: proc(a, b: Point) -> [dynamic]Point {
	dx, dy := i64(b.x) - i64(a.x), i64(b.y) - i64(a.y)
	ax, ay := abs(dx), abs(dy)
	sx: i64 = dx >= 0 ? 1 : -1
	sy: i64 = dy >= 0 ? 1 : -1
	pixels := make([dynamic]Point)
	if ax >= ay {
		for i in 0 ..= ax {
			k := ax == 0 ? 0 : nearest(i, ay, ax, sy > 0)
			append(&pixels, Point{i32(i64(a.x) + sx * i), i32(i64(a.y) + sy * k)})
		}
	} else {
		for i in 0 ..= ay {
			k := nearest(i, ax, ay, sx > 0)
			append(&pixels, Point{i32(i64(a.x) + sx * k), i32(i64(a.y) + sy * i)})
		}
	}
	return pixels
}

@(private = "file")
inside :: proc(p: Point) -> bool {
	return p.x >= 0 && p.x < 1024 && p.y >= 0 && p.y < 768
}

@(private = "file")
page_byte :: proc(state: ^u8, p: Point) -> u8 {
	address := SIGNAL_DRAW + u32(p.y) * 1024 + u32(p.x)
	return u8(u32(signal_read(state, address &~ 3)) >> (8 * (address & 3)))
}

@(private = "file")
put_byte :: proc(t: ^testing.T, state: ^u8, p: Point, value: u8) {
	address := SIGNAL_DRAW + u32(p.y) * 1024 + u32(p.x)
	word := u32(signal_read(state, address &~ 3))
	shift := 8 * (address & 3)
	signal_write(t, state, address &~ 3, word &~ (0xff << shift) | u32(value) << shift)
}

// Writes the registers and START 5, onto the draw page unless `dst` names a raw extent of `size`.
// Returns the START result and BLIT_EDGES, checks that the active state validates, and retires the
// line.
@(private = "file")
start_line :: proc(
	t: ^testing.T, state: ^u8, a, b: Point, color: u32, dst := SIGNAL_DRAW, stride := u32(0),
	size := u32(0), loc := #caller_location,
) -> (u32, u32) {
	signal_reg(t, state, 0x0d4, dst, loc)
	signal_reg(t, state, 0x0e8, size, loc)
	signal_reg(t, state, 0x0dc, xy(a), loc)
	signal_reg(t, state, 0x0e4, stride, loc)
	signal_reg(t, state, END_REG, xy(b), loc)
	signal_reg(t, state, 0x0ec, color, loc)
	signal_reg(t, state, 0x0c4, LINE, loc)
	result := signal_peek(state, 0x0c0) >> 4
	edges := signal_peek(state, 0x0c8)
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1), loc)
	signal_ticks(state, edges)
	return result, edges
}

@(private = "file")
rig :: proc(t: ^testing.T) -> []byte {
	devices := make([]byte, cpu.DEVICE_BYTES)
	cpu.cons32_devices_reset(&devices[0], cpu.RAM_BYTES)
	signal_buffered(t, &devices[0])
	return devices
}

// Checks that the box around the line, one pixel wider on every side, holds `color` exactly at
// the line's pixels inside the page and `background` elsewhere. Returns the drawn count.
@(private = "file")
expect_line :: proc(
	t: ^testing.T, state: ^u8, line: []Point, color, background: u8, loc := #caller_location,
) -> u32 {
	lo, hi := Point{1023, 767}, Point{0, 0}
	on := make(map[Point]bool)
	defer delete(on)
	for p in line {
		if inside(p) {
			lo = {min(lo.x, p.x), min(lo.y, p.y)}
			hi = {max(hi.x, p.x), max(hi.y, p.y)}
			on[p] = true
		}
	}
	for y in max(lo.y - 1, 0) ..= min(hi.y + 1, 767) {
		for x in max(lo.x - 1, 0) ..= min(hi.x + 1, 1023) {
			expected := Point{x, y} in on ? color : background
			testing.expect_value(t, page_byte(state, {x, y}), expected, loc)
		}
	}
	return u32(len(on))
}

@(test)
line_every_octant_matches_the_reference :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	c := Point{512, 384}
	ends := [?]Point {
		{37, 11}, {11, 37}, {-11, 37}, {-37, 11}, {-37, -11}, {-11, -37}, {11, -37}, {37, -11},
		{50, 0}, {-50, 0}, {0, 40}, {0, -40}, {20, 20}, {-20, -20}, {20, -20}, {-20, 20},
		{4, 1}, {-4, -1}, {1, 4}, {-1, -4}, {6, 3}, {-3, 6}, {0, 0},
	}
	for d in ends {
		b := Point{c.x + d.x, c.y + d.y}
		line := reference(c, b)
		defer delete(line)
		result, edges := start_line(t, state, c, b, 0x5a)
		testing.expect_value(t, result, u32(0))
		drawn := expect_line(t, state, line[:], 0x5a, 0)
		testing.expect_value(t, drawn, u32(len(line)))
		testing.expect_value(t, edges, 32 + 2 * drawn)
		// The reversed line draws the same pixels; drawing it in colour 0 erases this one.
		start_line(t, state, b, c, 0)
		expect_line(t, state, line[:], 0, 0)
	}
}

@(test)
line_tie_breaks_toward_plus_x_then_plus_y :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	// The spec's example: x = 2 is exactly halfway and goes to y = 1.
	expected := [?]Point{{0, 0}, {1, 0}, {2, 1}, {3, 1}, {4, 1}}
	start_line(t, state, {4, 1}, {0, 0}, 9)
	testing.expect_value(t, expect_line(t, state, expected[:], 9, 0), u32(5))
	start_line(t, state, {0, 0}, {4, 1}, 0)
	// Y-major: y = 2 of (0, 0)-(1, 4) is halfway and goes to x = 1.
	y_major := [?]Point{{0, 10}, {0, 11}, {1, 12}, {1, 13}, {1, 14}}
	start_line(t, state, {1, 14}, {0, 10}, 9)
	testing.expect_value(t, expect_line(t, state, y_major[:], 9, 0), u32(5))
}

@(test)
line_clipping_keeps_the_unclipped_pixels :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]

	// A bounding box that misses the page: an accepted zero-edge no-op that writes nothing.
	result, edges := start_line(t, state, {-100, -50}, {-10, -5}, 7)
	testing.expect_value(t, result, u32(0))
	testing.expect_value(t, edges, u32(0))
	testing.expect_value(t, page_byte(state, {0, 0}), u8(0))
	_, edges = start_line(t, state, {1024, 0}, {1030, 767}, 7)
	testing.expect_value(t, edges, u32(0))
	// The box (-1..0, -1..0) touches the page, so both steps are walked; neither pixel is inside.
	_, edges = start_line(t, state, {-1, 0}, {0, -1}, 7)
	testing.expect_value(t, edges, u32(32 + 2))
	testing.expect_value(t, page_byte(state, {0, 0}), u8(0))
	// Exactly: (-2, 0)-(2, 0) walks 2 undrawn steps and draws 3 pixels, in replace and in XOR.
	_, edges = start_line(t, state, {-2, 0}, {2, 0}, 7)
	testing.expect_value(t, edges, u32(32 + 2 + 2 * 3))
	signal_reg(t, state, MODE_REG, 1)
	_, edges = start_line(t, state, {-2, 0}, {2, 0}, 7)
	testing.expect_value(t, edges, u32(32 + 2 + 4 * 3))
	signal_reg(t, state, MODE_REG, 0)
	testing.expect_value(t, page_byte(state, {0, 0}), u8(0))

	cases := [?][2]Point {
		{{-20, -7}, {30, 12}},          // Crosses the top-left corner.
		{{1000, 750}, {1100, 790}},     // Crosses the bottom-right corner.
		{{-32768, 384}, {32767, 390}},  // Full range: 1,024 of 65,536 steps are drawn.
		{{7, -30000}, {9, 30000}},      // Y-major, steep, through the top and bottom.
	}
	for ends in cases {
		line := reference(ends[0], ends[1])
		defer delete(line)
		result, edges = start_line(t, state, ends[0], ends[1], 0x33)
		testing.expect_value(t, result, u32(0))
		drawn := expect_line(t, state, line[:], 0x33, 0)
		testing.expect(t, drawn > 0 && int(drawn) < len(line))
		// Ruling B-R8: one edge per undrawn step and two per drawn pixel.
		testing.expect_value(t, edges, 32 + (u32(len(line)) - drawn) + 2 * drawn)
		start_line(t, state, ends[0], ends[1], 0)
	}

	// A single point, inside and just outside.
	result, edges = start_line(t, state, {5, 5}, {5, 5}, 0x44)
	testing.expect_value(t, edges, u32(34))
	single := [?]Point{{5, 5}}
	expect_line(t, state, single[:], 0x44, 0)
	_, edges = start_line(t, state, {-1, 5}, {-1, 5}, 0x44)
	testing.expect_value(t, edges, u32(0))
}

@(test)
line_xor_twice_leaves_no_trace :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	for y in i32(90) ..< 130 {
		for x in i32(90) ..< 170 {
			put_byte(t, state, {x, y}, u8(x * 7 + y * 3))
		}
	}
	a, b := Point{100, 100}, Point{160, 121}
	line := reference(a, b)
	defer delete(line)
	signal_reg(t, state, MODE_REG, 1)
	result, edges := start_line(t, state, a, b, 0xff)
	testing.expect_value(t, result, u32(0))
	// A logic mode reads each destination transfer before writing it: 32 + 2 × 2 × P.
	testing.expect_value(t, edges, 32 + 4 * u32(len(line)))
	for p in line {
		testing.expect_value(t, page_byte(state, p), u8(p.x * 7 + p.y * 3) ~ 0xff)
	}
	start_line(t, state, b, a, 0xff)
	for y in i32(90) ..< 130 {
		for x in i32(90) ..< 170 {
			testing.expect_value(t, page_byte(state, {x, y}), u8(x * 7 + y * 3))
		}
	}
}

@(test)
line_operands_and_admission :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	signal_reg(t, state, END_REG, 0x8001_7fff)
	testing.expect_value(t, signal_peek(state, END_REG), u32(0x8001_7fff))
	reply := cpu.cons32_video_bus(state, .Write, cpu.VIDEO_BASE + END_REG, 0, 3, 1)
	testing.expect(t, reply != cpu.BUS_READY)
	testing.expect_value(t, signal_peek(state, END_REG), u32(0x8001_7fff))

	// A direct framebuffer is outside the operand set. A page stride, or a raw extent that is empty,
	// narrower than its stride allows, or past its region, is a bad format.
	result, _ := start_line(t, state, {0, 0}, {3, 3}, 1, SIGNAL_DIRECT_640)
	testing.expect_value(t, result, u32(3))
	result, _ = start_line(t, state, {0, 0}, {3, 3}, 1, SIGNAL_DRAW, 1024)
	testing.expect_value(t, result, u32(4))
	result, _ = start_line(t, state, {0, 0}, {3, 3}, 1, SIGNAL_SCRATCH, 8, 0)
	testing.expect_value(t, result, u32(4))
	result, _ = start_line(t, state, {0, 0}, {3, 3}, 1, SIGNAL_SCRATCH, 8, 4 << 16 | 9)
	testing.expect_value(t, result, u32(4))
	result, _ = start_line(t, state, {0, 0}, {3, 3}, 1, SIGNAL_TILE + 0x3fff0, 32, 4 << 16 | 16)
	testing.expect_value(t, result, u32(4))
	signal_reg(t, state, 0x0d4, SIGNAL_DRAW)
	signal_reg(t, state, 0x0dc, 0)

	// While a line runs, its page is locked and a second START reports a busy Blitter.
	signal_reg(t, state, 0x0e4, 0)
	signal_reg(t, state, 0x0c4, LINE)
	testing.expect_value(t, signal_peek(state, 0x0c0) >> 4, u32(0))
	testing.expect_value(t, signal_peek(state, 0x0c8), u32(32 + 2 * 4))
	locked := cpu.cons32_video_bus(state, .Read, SIGNAL_DRAW, 0, 15, 1)
	testing.expect(t, locked & ~u64(0xffff_ffff) != cpu.BUS_READY)
	signal_reg(t, state, 0x0c4, LINE)
	testing.expect_value(t, signal_peek(state, 0x0c0) >> 4, u32(1))
	signal_ticks(state, 40)
	testing.expect_value(t, page_byte(state, {3, 3}), u8(1))
	testing.expect(t, cpu.cons32_video_bus(state, .Write, cpu.VIDEO_BASE + 0x0c4, 6, 15, 1) != cpu.BUS_READY)
}

// Ruling B-R9: a raw destination's extent is BLIT_SIZE at BLIT_DST with BLIT_DST_STRIDE, and the
// line's coordinates are relative to it. Nothing outside the rectangle changes.
@(test)
line_into_a_scratch_rectangle :: proc(t: ^testing.T) {
	devices := rig(t)
	defer delete(devices)
	state := &devices[0]
	base, stride, w, h := SIGNAL_SCRATCH + 64, u32(32), i32(20), i32(10)
	a, b := Point{-3, -1}, Point{25, 12}
	line := reference(a, b)
	defer delete(line)
	on := make(map[Point]bool)
	defer delete(on)
	for p in line {
		if p.x >= 0 && p.x < w && p.y >= 0 && p.y < h {
			on[p] = true
		}
	}
	testing.expect(t, len(on) > 0 && len(on) < len(line))
	result, edges := start_line(t, state, a, b, 0x6c, base, stride, u32(h) << 16 | u32(w))
	testing.expect_value(t, result, u32(0))
	testing.expect_value(t, edges, 32 + u32(len(line) - len(on)) + 2 * u32(len(on)))
	// Rows -1 through h of the stride, all 32 columns: only the line's pixels are set.
	for y in i32(-1) ..= h {
		for x in i32(0) ..< i32(stride) {
			address := u32(i32(base) + y * i32(stride) + x)
			byte := u8(u32(signal_read(state, address &~ 3)) >> (8 * (address & 3)))
			testing.expect_value(t, byte, Point{x, y} in on ? u8(0x6c) : u8(0))
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
