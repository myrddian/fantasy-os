/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package videobench

import "core:fmt"
import "core:time"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

GLYPH_CONTROL :: 0x0f0
GLYPH_COLUMNS :: 128
GLYPH_ROWS :: 48

// Compose 1024 x 768 frames with the glyph plane off and then on, 128 x 48 opaque cells.
// The benchmark reports host time only and asserts nothing about it.
bench_glyph :: proc(iterations: int) -> bool {
	off, off_ok := glyph_compose_median(iterations, false)
	on, on_ok := glyph_compose_median(iterations, true)
	if !off_ok || !on_ok {
		return false
	}
	fmt.printfln("glyph_off_compose_ns=%d glyph_on_compose_ns=%d", i64(off), i64(on))
	return true
}

glyph_compose_median :: proc(iterations: int, plane: bool) -> (time.Duration, bool) {
	system: machine.Machine
	if !machine.init(&system) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		return 0, false
	}
	defer machine.destroy(&system)
	pixels, pixel_error := make([]byte, machine.MAX_RGB_BYTES)
	samples, sample_error := make([]time.Duration, iterations)
	if pixel_error != nil || sample_error != nil {
		fmt.eprintln("Could not allocate the benchmark buffers")
		return 0, false
	}
	defer delete(pixels)
	defer delete(samples)

	devices := &system.devices[0]
	if !setup_scene(devices) || !setup_glyph_plane(devices, plane) {
		return 0, false
	}
	clock: u64
	for i in 0..<iterations {
		if _, ok := measure_render(&system, RENDER_EDGES); !ok {
			return 0, false
		}
		advance_blank(&system, &clock)
		start := time.tick_now()
		composed := machine.frame_rgb(&system, pixels)
		samples[i] = time.tick_since(start)
		if !composed {
			fmt.eprintln("Could not compose the framebuffer")
			return 0, false
		}
	}
	return median(samples), true
}

setup_glyph_plane :: proc(devices: ^u8, plane: bool) -> bool {
	for row in u32(0)..<GLYPH_ROWS {
		for column in u32(0)..<GLYPH_COLUMNS {
			// Glyph 1..255, foreground 15, background 1, all opaque.
			cell := (row * GLYPH_COLUMNS + column) % 255 + 1 | 15 << 12 | 1 << 20
			if !write_video(devices, cpu.GLYPH_MAP_BASE + 512 * row + 4 * column, cell) {
				return false
			}
		}
	}
	for offset in u32(0)..<cpu.GLYPH_RAM_BYTES / 4 {
		if !write_video(devices, cpu.GLYPH_RAM_BASE + 4 * offset, 0xaa55aa55) {
			return false
		}
	}
	return write_video(devices, cpu.VIDEO_BASE + GLYPH_CONTROL, 1 if plane else 0)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
