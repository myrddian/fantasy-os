/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

// The glyph plane of peripherals v10 as a reader of the screen sees it, without bus side
// effects. The map is 128 × 96 little-endian cells. The registers are video words 35–37 (the
// working values a read returns) and 38–40 (the copies the last vertical blank latched).
GLYPH_COLUMNS :: 128
GLYPH_ROWS :: 96
GLYPH_WORKING_WORD :: 35
GLYPH_DISPLAY_WORD :: 38

Glyph_Registers :: struct {
	control, font, origin: u32,
}

// The glyph map sits at a different offset in each graphics layout (snapshot format v19), so the
// offset follows the machine's selection. A cell outside the map reads as zero.
read_glyph_cell :: proc(machine: ^Machine, x, y: int) -> u32 {
	if x < 0 || x >= GLYPH_COLUMNS || y < 0 || y >= GLYPH_ROWS {
		return 0
	}
	base := cpu.V2_GLYPH_MAP_OFFSET if machine.config.graphics == cpu.GRAPHICS_V2 else cpu.GLYPH_MAP_OFFSET
	offset := base + 4 * (y * GLYPH_COLUMNS + x)
	value, _ := endian.get_u32(machine.devices[offset:offset + 4], .Little)
	return value
}

read_glyph_registers :: proc(machine: ^Machine) -> (working, display: Glyph_Registers) {
	return glyph_register_words(machine, GLYPH_WORKING_WORD), glyph_register_words(machine, GLYPH_DISPLAY_WORD)
}

@(private)
glyph_register_words :: proc(machine: ^Machine, word: int) -> Glyph_Registers {
	words: [3]u32
	for &value, i in words {
		offset := cpu.VIDEO_OFFSET + 4 * (word + i)
		value, _ = endian.get_u32(machine.devices[offset:offset + 4], .Little)
	}
	return {words[0], words[1], words[2]}
}

// The character a cell shows when its font is code page 437: glyph numbers 0–255 map as
// console_read maps text cells, and higher numbers, which no CP437 font holds, are U+FFFD.
glyph_rune :: proc(cell: u32) -> rune {
	glyph := cell & 0xfff
	if glyph > 0xff {
		return 0xfffd
	}
	return cp437_rune(u8(glyph))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
