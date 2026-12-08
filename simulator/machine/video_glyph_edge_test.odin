/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

@(test)
glyph_plane_clips_negative_origin :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	glyph_hires(t, &rig, 1)
	glyph_raster_fill(t, &rig, 1016, 0, 1)
	glyph_cell(t, &rig, 0, 0, 65, 15, 1)
	// Origin (−4, −8): cell (0, 0) shows its right half and its lower half.
	glyph_reg(t, &rig, GLYPH_ORIGIN, 0xfff8fffc)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	for y in 0..<u32(8) {
		bits := glyph_font_row(&rig, 65, y + 8)
		for x in 0..<u32(4) {
			set := bits & (0x80 >> (x + 4)) != 0
			expected := set ? glyph_palette(&rig, 15) : glyph_palette(&rig, 1)
			testing.expect_value(t, glyph_pixel(&rig, x, y), expected)
		}
	}
	// Cell 127 ends at x 1019. Nothing is drawn after it, and cell 0's left half does not wrap.
	testing.expect_value(t, glyph_pixel(&rig, 1019, 0), glyph_palette(&rig, 0))
	for x in u32(1020)..<1024 {
		testing.expect_value(t, glyph_pixel(&rig, x, 0), glyph_palette(&rig, RASTER_INDEX))
	}
}

@(test)
glyph_plane_wide_cells_stop_at_raster_edge :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	solid: [32]u8
	for &b in solid {
		b = 0xff
	}
	glyph_bytes(t, &rig, 32 * 10, solid[:])
	glyph_hires(t, &rig, 1 | 2 << 1)
	glyph_cell(t, &rig, 63, 0, 10, 15, 1)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	testing.expect_value(t, glyph_pixel(&rig, 1007, 0), glyph_palette(&rig, 0))
	testing.expect_value(t, glyph_pixel(&rig, 1008, 15), glyph_palette(&rig, 15))
	testing.expect_value(t, glyph_pixel(&rig, 1023, 15), glyph_palette(&rig, 15))

	// Shifted right by 8, column 63 covers x 1016–1031 and is cut at x 1023 (Review Focus 2).
	glyph_raster_fill(t, &rig, 0, 0, 16)
	glyph_reg(t, &rig, GLYPH_ORIGIN, 8)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	for y in 0..<u32(16) {
		testing.expect_value(t, glyph_pixel(&rig, 1016, y), glyph_palette(&rig, 15))
		testing.expect_value(t, glyph_pixel(&rig, 1023, y), glyph_palette(&rig, 15))
		for x in 0..<u32(8) {
			testing.expect_value(t, glyph_pixel(&rig, x, y), glyph_palette(&rig, RASTER_INDEX))
		}
	}
}

@(private = "file")
expect_refusal :: proc(t: ^testing.T, rig: ^Glyph_Rig, offset, value, lanes, kind: u32) {
	devices := &rig.devices[0]
	address := cpu.VIDEO_BASE + offset
	refused := cpu.BUS_READY | cpu.BUS_REFUSED | u64(kind) << cpu.BUS_REFUSAL_SHIFT
	strict := cpu.cons32_devices_bus_profile(devices, .Write, address, value, lanes, cpu.BUS_PROFILE_V5_1)
	testing.expect_value(t, strict, refused)
	legacy := cpu.cons32_devices_bus(devices, .Write, address, value, lanes)
	testing.expect_value(t, legacy, cpu.BUS_READY | cpu.BUS_ERROR)
}

@(test)
glyph_plane_register_refusals :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	glyph_reg(t, &rig, GLYPH_CONTROL, 1 | 1 << 1)
	glyph_reg(t, &rig, GLYPH_FONT, 7)
	expect_refusal(t, &rig, GLYPH_CONTROL, 1 | 3 << 1, 15, 3) // Cell size 3: Value.
	expect_refusal(t, &rig, GLYPH_CONTROL, 1 << 3, 15, 3) // Reserved bit: Value.
	expect_refusal(t, &rig, GLYPH_FONT, 0x1000, 15, 3)
	expect_refusal(t, &rig, GLYPH_FONT, 1, 3, 2) // Partial lanes: Width.
	testing.expect_value(t, glyph_peek(&rig, GLYPH_CONTROL), u32(1 | 1 << 1))
	testing.expect_value(t, glyph_peek(&rig, GLYPH_FONT), u32(7))
	glyph_reg(t, &rig, GLYPH_FONT, 0xfff)
	glyph_reg(t, &rig, GLYPH_ORIGIN, 0xffffffff)
	testing.expect_value(t, glyph_peek(&rig, GLYPH_ORIGIN), u32(0xffffffff))

	// Offset 0FC and the bytes past each range stay unmapped.
	devices := &rig.devices[0]
	unmapped := cpu.BUS_READY | cpu.BUS_ERROR
	hole := u32(cpu.VIDEO_BASE + 0x0fc)
	reply := cpu.cons32_devices_bus_profile(devices, .Write, hole, 0, 15, cpu.BUS_PROFILE_V5_1)
	testing.expect_value(t, reply, unmapped)
	for address in ([?]u32{0xf02ac000, 0xf02b8000, 0xf02afffc}) {
		testing.expect_value(t, cpu.cons32_video_bus(devices, .Read, address, 0, 15, 1), unmapped)
	}
	testing.expect_value(t, cpu.cons32_devices_valid(devices), u32(1))
}

@(test)
glyph_plane_leaves_other_frames_alone :: proc(t: ^testing.T) {
	rig := glyph_rig_make()
	defer glyph_rig_destroy(&rig)
	baseline := make([]byte, len(rig.rgb))
	defer delete(baseline)
	glyph_cell(t, &rig, 0, 0, 65, 15, 1)

	// Raster 0 ignores an enabled plane: its text plane keeps the v2 rules.
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	copy(baseline, rig.rgb)
	glyph_reg(t, &rig, GLYPH_CONTROL, 1)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	testing.expect(t, string(baseline[:3 * 640 * 480]) == string(rig.rgb[:3 * 640 * 480]))

	// Raster 1 with the plane disabled shows the raster alone.
	glyph_reg(t, &rig, GLYPH_CONTROL, 0)
	glyph_reg(t, &rig, 0x010, 1)
	glyph_raster_fill(t, &rig, 0, 0, 16)
	glyph_vblank(&rig)
	if !glyph_compose(t, &rig) {
		return
	}
	testing.expect_value(t, glyph_pixel(&rig, 0, 0), glyph_palette(&rig, RASTER_INDEX))
	testing.expect_value(t, glyph_pixel(&rig, 8, 0), glyph_palette(&rig, 0))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
