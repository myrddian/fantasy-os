/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package videobench

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strconv"
import "core:time"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

SCENE_WIDTH :: 640
SCENE_HEIGHT :: 480
CLOCKS_PER_SECOND :: 16_000_000
FRAMES_PER_SECOND :: 60
SPRITE_SAMPLES :: 393_216
RENDER_EDGES :: 175_616
TILE_RAM :: 0xf0200000
SPRITE_TABLE :: 0xf0250000

main :: proc() {
	iterations, ok := parse_iterations(os.args[1:])
	if !ok {
		fmt.eprintln("Usage: cons32-videobench [--iterations N]")
		os.exit(2)
	}
	if !benchmark(iterations, false) || !benchmark(iterations, true) || !bench_glyph(iterations) ||
	   !bench_regions(iterations) || !bench_blitter_v2() {
		os.exit(1)
	}
}

parse_iterations :: proc(args: []string) -> (int, bool) {
	if len(args) == 0 {
		return 60, true
	}
	if len(args) != 2 || args[0] != "--iterations" {
		return 0, false
	}
	for digit in args[1] {
		if digit < '0' || digit > '9' {
			return 0, false
		}
	}
	value, ok := strconv.parse_int(args[1], 10)
	return value, ok && value > 0 && value <= max(int) / (3 * size_of(time.Duration))
}

benchmark :: proc(iterations: int, extended: bool) -> bool {
	system: machine.Machine
	if !machine.init(&system) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		return false
	}
	defer machine.destroy(&system)

	pixels, pixel_error := make([]byte, machine.MAX_RGB_BYTES)
	if pixel_error != nil {
		fmt.eprintln("Could not allocate the framebuffer")
		return false
	}
	defer delete(pixels)

	timings, timing_error := make([]time.Duration, 3 * iterations)
	if timing_error != nil {
		fmt.eprintln("Could not allocate timing samples")
		return false
	}
	defer delete(timings)
	render := timings[:iterations]
	blit := timings[iterations:2 * iterations]
	compose := timings[2 * iterations:]

	if !setup_scene(&system.devices[0]) {
		return false
	}
	clock: u64
	if extended && !setup_copper_blitter(&system, &clock) {
		return false
	}
	edges := u32(COPPER_RENDER_EDGES) if extended else u32(RENDER_EDGES)
	for i in 0..<iterations {
		duration, ok := measure_render(&system, edges)
		if !ok {
			return false
		}
		render[i] = duration
		advance_blank(&system, &clock)
		if extended {
			blit[i], ok = measure_blit(&system, &clock)
			if !ok {
				return false
			}
		}

		start := time.tick_now()
		composed := machine.frame_rgb(&system, pixels)
		compose[i] = time.tick_since(start)
		if !composed {
			fmt.eprintln("Could not compose the framebuffer")
			return false
		}
	}
	print_timings(extended, edges, median(render), median(blit), median(compose))
	return true
}

measure_render :: proc(system: ^machine.Machine, expected_edges: u32) -> (time.Duration, bool) {
	start := time.tick_now()
	reply := cpu.cons32_devices_bus(&system.devices[0], .Write, cpu.VIDEO_BASE + 0x004, 1, 15)
	duration := time.tick_since(start)
	edges, _ := machine.video_peek(system, machine.VIDEO_RENDER_EDGES_OFFSET)
	samples, _ := machine.video_peek(system, machine.VIDEO_SPRITE_SAMPLES_OFFSET)
	if reply != cpu.BUS_READY || edges != expected_edges || samples != SPRITE_SAMPLES {
		fmt.eprintfln("Unexpected benchmark workload: render_edges=%d sprite_samples=%d", edges, samples)
		return 0, false
	}
	return duration, true
}

advance_blank :: proc(system: ^machine.Machine, clock: ^u64) {
	// Round the next 60 Hz boundary up to a whole 16 MHz edge.
	frame := clock^ * FRAMES_PER_SECOND / CLOCKS_PER_SECOND + 1
	next := (frame * CLOCKS_PER_SECOND + FRAMES_PER_SECOND - 1) / FRAMES_PER_SECOND
	advance_edges(system, clock, next - clock^)
}

advance_edges :: proc(system: ^machine.Machine, clock: ^u64, edges: u64) {
	for _ in 0..<edges {
		cpu.cons32_devices_tick(&system.devices[0])
	}
	clock^ += edges
}

print_timings :: proc(extended: bool, edges: u32, render, blit, compose: time.Duration) {
	if extended {
		fmt.printfln("copper_render_edges=%d blit_edges=%d copper_render_ns=%d blit_ns=%d copper_compose_ns=%d",
			edges, BLIT_EDGES, i64(render), i64(blit), i64(compose))
		return
	}
	fmt.printfln("render_edges=%d render_ns=%d compose_ns=%d", edges, i64(render), i64(compose))
}

median :: proc(samples: []time.Duration) -> time.Duration {
	slice.sort(samples)
	upper := samples[len(samples) / 2]
	lower := samples[(len(samples) - 1) / 2]
	return lower + (upper - lower) / 2
}

setup_scene :: proc(devices: ^u8) -> bool {
	registers := [?][2]u32{
		{0x010, 1},
		{0x014, SCENE_HEIGHT << 16 | SCENE_WIDTH},
		{0x040, 0x007}, // BG0 at priority 3.
		{0x060, 0x3005}, // BG1 affine and wrapping at priority 2.
		{0x068, 56756}, // cos(30 degrees) in 16.16.
		{0x06c, 0xffff8000}, // -sin(30 degrees).
		{0x070, 32768},
		{0x074, 56756},
		{0x080, 3}, // The 1280 x 960 scene window is clipped to the 1024 x 768 raster.
		{0x08c, cpu.HIRES_HEIGHT << 16 | cpu.HIRES_WIDTH},
	}
	for reg in registers {
		if !write_video(devices, cpu.VIDEO_BASE + reg[0], reg[1]) {
			return false
		}
	}

	// Populate every tile of the large sprite with opaque texels.
	for offset in 0..<4096 * 32 / 4 {
		if !write_video(devices, TILE_RAM + u32(4 * offset), 0x76543211) {
			return false
		}
	}

	// 640 x 480 destination samples with a 512 x 512 affine source.
	// The inverse scales are 512/640 and 512/480 in 16.16.
	large := [?]u32{
		0, 0, 63 << 24 | 63 << 16, 0x113,
		52429, 0, 0, 69905, 0, (SCENE_HEIGHT - 1) << 16 | (SCENE_WIDTH - 1),
	}
	// The remaining 336 x 256 samples exactly fill the budget.
	small := [?]u32{0, 0, 31 << 24 | 41 << 16, 0x201}
	return write_sprite(devices, 0, large[:]) && write_sprite(devices, 1, small[:])
}

write_sprite :: proc(devices: ^u8, index: u32, words: []u32) -> bool {
	for word, offset in words {
		if !write_video(devices, SPRITE_TABLE + 64 * index + u32(4 * offset), word) {
			return false
		}
	}
	return true
}

write_video :: proc(devices: ^u8, address, value: u32) -> bool {
	reply: u64
	if address < cpu.GFX_BASE {
		reply = cpu.cons32_devices_bus(devices, .Write, address, value, 15)
	} else {
		reply = cpu.cons32_video_bus(devices, .Write, address, value, 15, 1)
	}
	if reply != cpu.BUS_READY {
		fmt.eprintfln("Could not write graphics address %08x", address)
		return false
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
