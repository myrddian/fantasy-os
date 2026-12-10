/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

// The host helpers that read display memory must follow the machine's graphics selection: a V1
// offset applied to a V2 device array reads other state. Each test writes through the guest bus,
// which is layout-aware, and reads back through the helper.

@(private = "file")
TEXT_RAM :: u32(0xf0057000)

// The glyph windows go through the video bus; registers and text RAM through the device bus.
@(private = "file")
bus_write :: proc(t: ^testing.T, system: ^Machine, address, value, lanes: u32) {
	reply: u64
	if address >= cpu.GFX_BASE {
		reply = cpu.cons32_video_bus(&system.devices[0], .Write, address, value, lanes, 1)
	} else {
		reply = cpu.cons32_devices_bus(&system.devices[0], .Write, address, value, lanes)
	}
	testing.expect_value(t, reply, cpu.BUS_READY)
}

@(test)
glyph_cells_follow_the_selection :: proc(t: ^testing.T) {
	for config in ([2]Machine_Config{V1_CONFIG, V2_MIN_CONFIG}) {
		system: Machine
		if !testing.expect(t, init(&system, config = config)) {
			return
		}
		defer destroy(&system)
		bus_write(t, &system, GLYPH_MAP, 0x00a1_2345, 15)
		bus_write(t, &system, GLYPH_MAP + 512 * 95 + 4 * 127, 0x0123_4567, 15)
		bus_write(t, &system, GLYPH_MAP + 512 * 3 + 4 * 5, 0x0bad_f00d & 0x1fff_ffff, 15)
		testing.expect_value(t, read_glyph_cell(&system, 0, 0), 0x00a1_2345)
		testing.expect_value(t, read_glyph_cell(&system, 127, 95), 0x0123_4567)
		testing.expect_value(t, read_glyph_cell(&system, 5, 3), 0x0bad_f00d & 0x1fff_ffff)
		testing.expect_value(t, read_glyph_cell(&system, 1, 0), 0)
		base := cpu.V2_GLYPH_MAP_OFFSET if config.graphics == cpu.GRAPHICS_V2 else cpu.GLYPH_MAP_OFFSET
		stored, _ := endian.get_u32(system.devices[base:][:4], .Little)
		testing.expect_value(t, stored, 0x00a1_2345)
		testing.expect_value(t, read_glyph_cell(&system, 128, 0), 0)
		testing.expect_value(t, read_glyph_cell(&system, 0, 96), 0)
		testing.expect_value(t, read_glyph_cell(&system, -1, 0), 0)
	}
}

@(test)
glyph_registers_follow_the_selection :: proc(t: ^testing.T) {
	for config in ([2]Machine_Config{V1_CONFIG, V2_MIN_CONFIG}) {
		system: Machine
		if !testing.expect(t, init(&system, config = config)) {
			return
		}
		defer destroy(&system)
		bus_write(t, &system, cpu.VIDEO_BASE + GLYPH_FONT, 0, 15)
		bus_write(t, &system, cpu.VIDEO_BASE + GLYPH_ORIGIN, 8 << 16 | 4, 15)
		working, display := read_glyph_registers(&system)
		testing.expect_value(t, working.origin, 8 << 16 | 4)
		testing.expect_value(t, display.origin, 0)
		peeked, _ := video_peek(&system, GLYPH_ORIGIN)
		testing.expect_value(t, working.origin, peeked)
	}
}

@(test)
text_cells_follow_the_selection :: proc(t: ^testing.T) {
	for config in ([2]Machine_Config{V1_CONFIG, V2_MIN_CONFIG}) {
		system: Machine
		if !testing.expect(t, init(&system, config = config)) {
			return
		}
		defer destroy(&system)
		// Cell (3, 2) is bytes 2 * (80 * 2 + 3) = 326 and 327: character 'Q', attribute 0x1e.
		bus_write(t, &system, TEXT_RAM + 324, 'Q' << 16 | 0x1e << 24, 12)
		char, attribute := text_cell(&system, 3, 2)
		testing.expect_value(t, char, 'Q')
		testing.expect_value(t, attribute, 0x1e)
		char, attribute = text_cell(&system, 4, 2)
		testing.expect_value(t, char, ' ')
		testing.expect_value(t, attribute, 7)
		char, _ = text_cell(&system, 80, 0)
		testing.expect_value(t, char, 0)
		row := text_row(&system, 2)
		defer delete(row)
		testing.expect_value(t, row, "   Q")
	}
}

@(test)
front_raster_is_refused_on_v2 :: proc(t: ^testing.T) {
	v1, v2: Machine
	if !testing.expect(t, init(&v1)) || !testing.expect(t, init(&v2, config = V2_MIN_CONFIG)) {
		return
	}
	defer destroy(&v1)
	defer destroy(&v2)
	pixels, width := front_raster(&v1)
	testing.expect_value(t, len(pixels), 640 * 480)
	testing.expect_value(t, width, 640)
	pixels, _ = front_raster(&v2)
	testing.expect(t, pixels == nil)
}
