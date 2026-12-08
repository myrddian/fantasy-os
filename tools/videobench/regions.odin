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

REGION_REG :: 0x200

// Compose 1024 x 768 frames with the reset region table, which shows the raster in place, and
// with four remapped panes over it: two scrolled side by side, a split strip and a pane that
// shows another part of the page. Host time only; nothing is asserted about it.
bench_regions :: proc(iterations: int) -> bool {
	identity, identity_ok := region_compose_median(iterations, false)
	remapped, remapped_ok := region_compose_median(iterations, true)
	if !identity_ok || !remapped_ok {
		return false
	}
	fmt.printfln("region_identity_compose_ns=%d region_remapped_compose_ns=%d", i64(identity),
		i64(remapped))
	return true
}

region_compose_median :: proc(iterations: int, remapped: bool) -> (time.Duration, bool) {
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
	if !setup_scene(devices) || (remapped && !setup_regions(devices)) {
		return 0, false
	}
	clock: u64
	for i in 0 ..< iterations {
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

// Origin, size, source and scroll of regions 1-4, each word two 16-bit fields.
setup_regions :: proc(devices: ^u8) -> bool {
	panes := [4][4]u32 {
		{0x00400020, 0x02c001c0, 0x00400020, 0x00250000}, // scrolled 37 rows
		{0x00400200, 0x02c001c0, 0x00400200, 0x0000000a}, // scrolled 10 columns
		{0x02f00000, 0x00100400, 0x00000000, 0x00000100}, // a strip showing the top rows
		{0x01000140, 0x00800100, 0x02000300, 0x00100020}, // another part of the page
	}
	for pane, i in panes {
		for word, j in pane {
			address := cpu.VIDEO_BASE + REGION_REG + 16 * u32(i + 1) + 4 * u32(j)
			if !write_video(devices, address, word) {
				return false
			}
		}
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
