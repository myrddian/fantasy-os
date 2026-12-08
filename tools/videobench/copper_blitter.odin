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

COPPER_MOVES :: cpu.COPPER_BANK_BYTES / 8 - 1
COPPER_RENDER_EDGES :: RENDER_EDGES + 2 * COPPER_MOVES + 1
BLIT_EDGES :: 1_579_040

SCENE_COPPER :: 0x094
SCENE_COPPER_STATUS :: 0x098
DISPLAY_COPPER :: 0x09c
DISPLAY_COPPER_STATUS :: 0x0a0
RASTER_BUFFER_CONTROL :: 0x0a4
RASTER_BUFFER_STATUS :: 0x0a8
RASTER_FLIP :: 0x0ac
RASTER_FLIPS_1024 :: 0x0b8
BLIT_STATUS :: 0x0c0
BLIT_START :: 0x0c4
BLIT_DURATION :: 0x0c8
BLIT_REMAINING :: 0x0cc
BLIT_SRC :: 0x0d0
BLIT_DST :: 0x0d4
BLIT_SIZE :: 0x0e8
BLIT_COLOR :: 0x0ec

BUFFER_1024 :: 2
BLIT_COLOR_KEY :: 3
SCENE_BG0_SCROLL :: 0x001
DISPLAY_RASTER_RGB :: 0x100
DISPLAY_SCENE_RGB :: 0x200

write_copper_list :: proc(devices: ^u8, base: u32, display: bool) -> bool {
	height := u32(cpu.HIRES_HEIGHT) if display else u32(SCENE_HEIGHT)
	for i in u32(0)..<COPPER_MOVES {
		// Spread the list across the whole viewport within the eight-move row limit.
		row := i * height / COPPER_MOVES
		target := u32(SCENE_BG0_SCROLL)
		value := i
		if display {
			target = DISPLAY_RASTER_RGB if i % 2 == 0 else DISPLAY_SCENE_RGB + 1
			value = ((i & 0xff) << 8) | 0x20
		}
		address := base + 8 * i
		command := (u32(1) << 31) | (target << 10) | row
		if !write_video(devices, address, command) || !write_video(devices, address + 4, value) {
			return false
		}
	}
	end := base + 8 * COPPER_MOVES
	return write_video(devices, end, 0) && write_video(devices, end + 4, 0)
}

setup_copper_blitter :: proc(system: ^machine.Machine, clock: ^u64) -> bool {
	devices := &system.devices[0]
	if !write_copper_list(devices, cpu.COPPER_BANK_BASE, false) ||
	   !write_copper_list(devices, cpu.COPPER_BANK_BASE + 2 * cpu.COPPER_BANK_BYTES, true) {
		return false
	}
	registers := [?][2]u32{
		{SCENE_COPPER, 1},
		{DISPLAY_COPPER, 1},
		{RASTER_BUFFER_CONTROL, BUFFER_1024},
		{BLIT_SRC, cpu.GFX_BASE},
		{BLIT_DST, cpu.GFX_BASE},
		{BLIT_SIZE, cpu.HIRES_HEIGHT << 16 | cpu.HIRES_WIDTH},
		{BLIT_COLOR, 0xff},
	}
	for reg in registers {
		if !write_video(devices, cpu.VIDEO_BASE + reg[0], reg[1]) {
			return false
		}
	}
	advance_blank(system, clock)
	// Give both pages a key byte in every row. The other pixels exercise the write path.
	for page in 0..<2 {
		for row in u32(0)..<cpu.HIRES_HEIGHT {
			if !write_video(devices, cpu.GFX_BASE + row * cpu.HIRES_WIDTH, 0xff) {
				return false
			}
		}
		if page == 0 {
			if !write_video(devices, cpu.VIDEO_BASE + RASTER_FLIP, BUFFER_1024) {
				return false
			}
			advance_blank(system, clock)
		}
	}
	return true
}

measure_blit :: proc(system: ^machine.Machine, clock: ^u64) -> (time.Duration, bool) {
	devices := &system.devices[0]
	flips, _ := machine.video_peek(system, RASTER_FLIPS_1024)
	start := time.tick_now()
	reply := cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + BLIT_START, BLIT_COLOR_KEY, 15)
	duration := time.tick_since(start)
	status, _ := machine.video_peek(system, BLIT_STATUS)
	edges, _ := machine.video_peek(system, BLIT_DURATION)
	if reply != cpu.BUS_READY || status != 1 || edges != BLIT_EDGES {
		fmt.eprintfln("Unexpected benchmark blit: status=%d blit_edges=%d", status, edges)
		return 0, false
	}
	if !write_video(devices, cpu.VIDEO_BASE + RASTER_FLIP, BUFFER_1024) {
		return 0, false
	}
	advance_edges(system, clock, BLIT_EDGES - 1)
	before, _ := machine.video_peek(system, RASTER_FLIPS_1024)
	remaining, _ := machine.video_peek(system, BLIT_REMAINING)
	if before != flips || remaining != 1 {
		fmt.eprintln("Benchmark blit or flip retired early")
		return 0, false
	}
	advance_edges(system, clock, 1)
	status, _ = machine.video_peek(system, BLIT_STATUS)
	if status != 0 {
		fmt.eprintln("Benchmark blit did not retire on the expected edge")
		return 0, false
	}
	advance_blank(system, clock)
	after, _ := machine.video_peek(system, RASTER_FLIPS_1024)
	buffer_status, _ := machine.video_peek(system, RASTER_BUFFER_STATUS)
	scene, _ := machine.video_peek(system, SCENE_COPPER_STATUS)
	display, _ := machine.video_peek(system, DISPLAY_COPPER_STATUS)
	if after != flips + 1 || buffer_status & (BUFFER_1024 << 8) != 0 || scene != 1 || display != 1 {
		fmt.eprintln("Benchmark frame did not publish the blit and both Copper lists")
		return 0, false
	}
	return duration, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
