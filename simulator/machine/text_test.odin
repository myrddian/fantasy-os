/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:strconv"
import "core:strings"
import "core:testing"
import cpu "cons32:simulator/bindings"

// The font source is embedded only under `odin test`. The expected glyph bits are read
// from the text art itself, independently of the generated C header.
when ODIN_TEST {
	FONT_ART :: #load("../../assets/font8x16.txt", string)
} else {
	FONT_ART :: ""
}

// Returns the 16 rows of the glyph for `code`, most significant bit leftmost.
glyph_rows :: proc(code: int) -> (rows: [16]u8, ok: bool) {
	lines := strings.split_lines(FONT_ART)
	defer delete(lines)
	for line, index in lines {
		value, parsed := strconv.parse_int(line, 16)
		if len(line) != 2 || line[0] == ';' || !parsed || value != code || index + 16 >= len(lines) {
			continue
		}
		for row in 0 ..< 16 {
			text := lines[index + 1 + row]
			if len(text) != 8 {
				return rows, false
			}
			for x in 0 ..< 8 {
				if text[x] == '#' {
					rows[row] |= u8(0x80) >> uint(x)
				}
			}
		}
		return rows, true
	}
	return rows, false
}

set_cell :: proc(machine: ^Machine, x, y: int, char, attribute: u8) {
	offset := cpu.TEXT_OFFSET + 2 * (80 * y + x)
	machine.devices[offset] = char
	machine.devices[offset + 1] = attribute
}

set_register :: proc(machine: ^Machine, index: int, value: u32) {
	offset := cpu.REGISTER_OFFSET + 4 * index
	endian.put_u32(machine.devices[offset:offset + 4], .Little, value)
}

pixel_at :: proc(pixels: []byte, x, y: int) -> [3]u8 {
	base := 3 * (SCREEN_WIDTH * y + x)
	return {pixels[base], pixels[base + 1], pixels[base + 2]}
}

render :: proc(t: ^testing.T, machine: ^Machine) -> []byte {
	pixels := make([]byte, RGB_BYTES)
	testing.expect(t, frame_rgb(machine, pixels))
	return pixels
}

@(test)
printable_glyphs_have_pixels :: proc(t: ^testing.T) {
	for code in 0x21 ..= 0x7E {
		rows, found := glyph_rows(code)
		testing.expectf(t, found && rows != {}, "glyph %02X is missing or blank", code)
	}
}

@(test)
text_glyph_pixels :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	rows, found := glyph_rows(0x41)
	testing.expect(t, found && rows != {})

	set_cell(&system, 0, 0, 0x41, 0x1E)
	set_register(&system, MODE_INDEX, 1)
	set_register(&system, CURSOR_STYLE_INDEX, 0) // the reset cursor would cover rows 14 and 15
	pixels := render(t, &system)
	defer delete(pixels)
	foreground, background := palette_rgb(&system, 14), palette_rgb(&system, 1)
	set_count := 0
	for y in 0 ..< 16 {
		for x in 0 ..< 8 {
			is_set := rows[y] & (u8(0x80) >> uint(x)) != 0
			expected := foreground if is_set else background
			set_count += 1 if is_set else 0
			testing.expectf(t, pixel_at(pixels, x, y) == expected, "pixel %d,%d", x, y)
		}
	}
	testing.expect(t, set_count > 0 && set_count < 128)

	// Neighbouring cells hold a space on black: the whole cell is palette entry 0.
	black := palette_rgb(&system, 0)
	testing.expect(t, pixel_at(pixels, 8, 0) == black && pixel_at(pixels, 639, 479) == black)
	char, attribute := text_cell(&system, 0, 0)
	testing.expect(t, char == 0x41 && attribute == 0x1E)
	char, attribute = text_cell(&system, 1, 0)
	testing.expect(t, char == 0x20 && attribute == 0x07)
	char, attribute = text_cell(&system, 80, 0)
	testing.expect(t, char == 0 && attribute == 0)
}

@(test)
font_zero_renders_background :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	for row in 0 ..< 16 {
		system.devices[cpu.FONT_OFFSET + 16 * 0x41 + row] = 0
	}
	set_cell(&system, 3, 2, 0x41, 0x5A)
	set_register(&system, MODE_INDEX, 1)
	pixels := render(t, &system)
	defer delete(pixels)
	expected := palette_rgb(&system, 5)
	for y in 0 ..< 16 {
		for x in 0 ..< 8 {
			testing.expect(t, pixel_at(pixels, 24 + x, 32 + y) == expected)
		}
	}
}

@(test)
text_over_framebuffer :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	rows, _ := glyph_rows(0x41)
	for index in 0 ..< cpu.FRAME_BYTES {
		system.devices[index] = 10
	}
	set_cell(&system, 0, 0, 0x41, 0x1E)
	set_register(&system, MODE_INDEX, 2)
	set_register(&system, CURSOR_STYLE_INDEX, 0)
	pixels := render(t, &system)
	defer delete(pixels)
	foreground, behind := palette_rgb(&system, 14), palette_rgb(&system, 10)
	for y in 0 ..< 16 {
		for x in 0 ..< 8 {
			is_set := rows[y] & (u8(0x80) >> uint(x)) != 0
			expected := foreground if is_set else behind
			testing.expectf(t, pixel_at(pixels, x, y) == expected, "pixel %d,%d", x, y)
		}
	}
	testing.expect(t, pixel_at(pixels, 100, 100) == behind)

	set_register(&system, MODE_INDEX, 0)
	plain := render(t, &system)
	defer delete(plain)
	testing.expect(t, pixel_at(plain, 0, 0) == behind && pixel_at(plain, 3, 3) == behind)
}

@(test)
cursor_overlay :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	set_register(&system, MODE_INDEX, 1)
	// Reset style is visible, blinking, scanlines 14 to 15, in the cell's foreground colour.
	pixels := render(t, &system)
	black, gray := palette_rgb(&system, 0), palette_rgb(&system, 7)
	for x in 0 ..< 8 {
		testing.expect(t, pixel_at(pixels, x, 13) == black)
		testing.expect(t, pixel_at(pixels, x, 14) == gray && pixel_at(pixels, x, 15) == gray)
	}
	testing.expect(t, pixel_at(pixels, 8, 14) == black && pixel_at(pixels, 0, 16 + 14) == black)
	delete(pixels)

	set_register(&system, CURSOR_INDEX, 80) // x = 80 is outside the grid
	pixels = render(t, &system)
	testing.expect(t, pixel_at(pixels, 0, 14) == black && pixel_at(pixels, 639, 14) == black)
	delete(pixels)

	set_register(&system, CURSOR_INDEX, 2 << 8 | 1) // cell (1, 2), invisible
	set_register(&system, CURSOR_STYLE_INDEX, 0xFE02)
	pixels = render(t, &system)
	testing.expect(t, pixel_at(pixels, 8, 32 + 14) == black)
	delete(pixels)

	set_register(&system, CURSOR_STYLE_INDEX, 0x2501) // scanlines 5 to 2: nothing drawn
	pixels = render(t, &system)
	testing.expect(t, pixel_at(pixels, 8, 32 + 3) == black)
	delete(pixels)

	set_register(&system, CURSOR_STYLE_INDEX, 0x5201) // scanlines 2 to 5
	pixels = render(t, &system)
	testing.expect(t, pixel_at(pixels, 8, 32 + 1) == black && pixel_at(pixels, 15, 32 + 2) == gray)
	testing.expect(t, pixel_at(pixels, 8, 32 + 5) == gray && pixel_at(pixels, 8, 32 + 6) == black)
	delete(pixels)

	set_register(&system, MODE_INDEX, 0) // the framebuffer alone shows no cursor
	pixels = render(t, &system)
	testing.expect(t, pixel_at(pixels, 8, 32 + 3) == black)
	delete(pixels)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
