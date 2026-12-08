/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

@(test)
glyph_plane_draws_boot_font :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	// Reset copies the boot font into glyphs 0–255.
	for row in 0..<u32(16) {
		word := GLYPH_RAM + 16 * 65 + (row &~ 3)
		reply := cpu.cons32_video_bus(&rig.devices[0], .Read, word, 0, 15, 1)
		testing.expect_value(t, u8(reply >> (8 * (row & 3))), glyph_font_row(&rig, 65, row))
	}
	glyph_hires(t, &rig, 1)
	glyph_cell(t, &rig, 0, 0, 65, 15, 1)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	for row in 0..<u32(16) {
		glyph_expect_row(t, &rig, 0, row, glyph_font_row(&rig, 65, row), glyph_palette(&rig, 1))
	}
	// A zero cell is glyph 0 in colour 0 on colour 0.
	testing.expect_value(t, glyph_pixel(&rig, 8, 0), glyph_palette(&rig, 0))
}

@(test)
glyph_plane_transparent_background :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	glyph_hires(t, &rig, 1)
	glyph_raster_fill(t, &rig, 0, 0, 16)
	glyph_cell(t, &rig, 0, 0, 65, 15, 1, true)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	for row in 0..<u32(16) {
		glyph_expect_row(t, &rig, 0, row, glyph_font_row(&rig, 65, row), glyph_palette(&rig, RASTER_INDEX))
	}
}

@(test)
glyph_plane_cell_sizes :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	// 8 × 8: glyph 3 is bytes 24–31.
	small := [8]u8{0x81, 0x42, 0x24, 0x18, 0xf0, 0x0f, 0xaa, 0x55}
	glyph_bytes(t, &rig, 24, small[:])
	glyph_hires(t, &rig, 1 | 1 << 1)
	glyph_cell(t, &rig, 1, 1, 3, 15, 1)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	for row in 0..<u32(8) {
		glyph_expect_row(t, &rig, 8, 8 + row, small[row], glyph_palette(&rig, 1))
	}

	// 16 × 16: glyph 2 is bytes 64–95, two per row, left byte first.
	wide: [32]u8
	for row in 0..<16 {
		wide[2 * row], wide[2 * row + 1] = u8(0x80 >> u32(row % 8)), u8(row)
	}
	glyph_bytes(t, &rig, 64, wide[:])
	glyph_reg(t, &rig, GLYPH_CONTROL, 1 | 2 << 1)
	glyph_cell(t, &rig, 1, 0, 2, 15, 1)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	for row in 0..<u32(16) {
		glyph_expect_row(t, &rig, 16, row, wide[2 * row], glyph_palette(&rig, 1))
		glyph_expect_row(t, &rig, 24, row, wide[2 * row + 1], glyph_palette(&rig, 1))
	}
}

@(test)
glyph_plane_font_base_and_wrap :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	based := [16]u8 {
		0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
		0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x01,
	}
	glyph_bytes(t, &rig, 16 * 256, based[:])
	glyph_hires(t, &rig, 1)
	glyph_reg(t, &rig, GLYPH_FONT, 256)
	glyph_cell(t, &rig, 0, 0, 0, 15, 1)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	for row in 0..<u32(16) {
		glyph_expect_row(t, &rig, 0, row, based[row], glyph_palette(&rig, 1))
	}

	// (2,047 + 5) × 16 = 32,832, which wraps to byte 64, glyph 4 (Review Focus 6).
	wrapped := [16]u8{0xfe, 0xfd, 0xfb, 0xf7, 0xef, 0xdf, 0xbf, 0x7f, 1, 2, 4, 8, 16, 32, 64, 128}
	glyph_bytes(t, &rig, 64, wrapped[:])
	glyph_reg(t, &rig, GLYPH_FONT, 2047)
	glyph_cell(t, &rig, 0, 0, 5, 15, 1)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	for row in 0..<u32(16) {
		glyph_expect_row(t, &rig, 0, row, wrapped[row], glyph_palette(&rig, 1))
	}
}

@(test)
glyph_plane_registers_latch_at_vertical_blank :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	glyph_hires(t, &rig, 1)
	glyph_cell(t, &rig, 0, 0, 65, 15, 1)
	glyph_vblank(&rig)
	glyph_reg(t, &rig, GLYPH_FONT, 1)
	glyph_reg(t, &rig, GLYPH_ORIGIN, 8)
	testing.expect_value(t, glyph_peek(&rig, GLYPH_FONT), u32(1))
	testing.expect_value(t, glyph_peek(&rig, GLYPH_ORIGIN), u32(8))
	if !glyph_compose(t, &rig) {
		return
	}
	// The frame still shows `A` at the old origin until the next blank (Review Focus 1).
	for row in 0..<u32(16) {
		glyph_expect_row(t, &rig, 0, row, glyph_font_row(&rig, 65, row), glyph_palette(&rig, 1))
	}
	// A map write shows at once, as text RAM does.
	glyph_cell(t, &rig, 1, 0, 66, 15, 1)
	if !glyph_compose(t, &rig) {
		return
	}
	glyph_expect_row(t, &rig, 8, 3, glyph_font_row(&rig, 66, 3), glyph_palette(&rig, 1))

	glyph_vblank(&rig)
	glyph_reg(t, &rig, GLYPH_CONTROL, 0)
	if !glyph_compose(t, &rig) {
		return
	}
	for row in 0..<u32(16) {
		glyph_expect_row(t, &rig, 8, row, glyph_font_row(&rig, 66, row), glyph_palette(&rig, 1))
	}
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	testing.expect_value(t, glyph_pixel(&rig, 8, 3), glyph_palette(&rig, 0))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
