/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

SCREEN_WIDTH :: cpu.SCREEN_WIDTH
SCREEN_HEIGHT :: cpu.SCREEN_HEIGHT
RGB_BYTES :: 3 * SCREEN_WIDTH * SCREEN_HEIGHT
MAX_RGB_BYTES :: 3 * cpu.HIRES_WIDTH * cpu.HIRES_HEIGHT

VIDEO_STATUS_OFFSET :: 0x000
VIDEO_FRAME_OFFSET :: 0x008
VIDEO_PUBLISHED_OFFSET :: 0x00c
VIDEO_PAGE_STATUS_OFFSET :: 0x0a8 // active pages in bits 1:0, front pages in bits 5:4 (mmio-v5.md)
RASTER_OFFSET :: 0x010
VIDEO_SPRITE_RESULT_OFFSET :: 0x01c
VIDEO_SPRITE_SAMPLES_OFFSET :: 0x020
VIDEO_RENDER_EDGES_OFFSET :: 0x024
MAX_VBLANKS :: 100_000

video_peek :: proc(machine: ^Machine, offset: u32) -> (value: u32, ok: bool) {
	ok = cpu.cons32_video_peek(&machine.devices[0], offset, &value) != 0
	return
}

frame_size :: proc(machine: ^Machine) -> (width, height: int) {
	raster, _ := video_peek(machine, RASTER_OFFSET)
	if raster == 1 {
		return cpu.HIRES_WIDTH, cpu.HIRES_HEIGHT
	}
	return SCREEN_WIDTH, SCREEN_HEIGHT
}

clocks_to_vblank :: proc(machine: ^Machine) -> u32 {
	return u32(cpu.cons32_machine_vblank_clocks(&machine.devices[0], 1))
}

// Fills the active frame prefix and returns false if pixels is too small.
frame_rgb :: proc(machine: ^Machine, pixels: []byte) -> bool {
	if len(pixels) == 0 {
		return false
	}
	capacity := u32(min(len(pixels), MAX_RGB_BYTES))
	width, height: u32
	return cpu.cons32_video_compose(&machine.devices[0], &pixels[0], capacity, &width, &height) != 0
}

// Returns false for an invalid count or exhausted guard. Halt and fault are reported in state.
run_vblanks :: proc(machine: ^Machine, count: u32) -> (Run_Result, bool) {
	if count == 0 || count > MAX_VBLANKS {
		return {}, false
	}
	if !machine.profile.active {
		return batch_vblanks(machine, count)
	}

	result: Run_Result
	start, _ := video_peek(machine, VIDEO_FRAME_OFFSET)
	target := start + count // FRAME and its target wrap modulo 2^32.
	limit := u64(count) * 266_667 + 4096
	phase := cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
	reached := false
	for result.clocks < limit && phase != .Halted && phase != .Faulted {
		event := clock_edge(machine, nil)
		if event == .Idle {
			break
		}
		result.clocks += 1
		// HALT retires. A fault returns Trapped and ends the loop before the final inspect.
		if event == .Retired {
			result.retired += 1
			phase = cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
		}
		frame, _ := video_peek(machine, VIDEO_FRAME_OFFSET)
		reached = frame == target
		if reached || event == .Trapped {
			break
		}
	}
	result.state = inspect(machine)
	return result, reached || result.state.phase == .Halted || result.state.phase == .Faulted
}

@(private)
batch_vblanks :: proc(machine: ^Machine, count: u32) -> (Run_Result, bool) {
	result: Run_Result
	start, _ := video_peek(machine, VIDEO_FRAME_OFFSET)
	phase := cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
	if phase != .Halted && phase != .Faulted {
		left := cpu.cons32_machine_vblank_clocks(&machine.devices[0], count)
		for left != 0 {
			limit := u32(min(left, u64(max(u32))))
			clocks, retired, _ := batch_edges(machine, limit, true)
			result.clocks += u64(clocks)
			result.retired += u64(retired)
			left -= u64(clocks)
			phase = cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
			if clocks < limit || phase == .Halted || phase == .Faulted {
				break
			}
		}
	}
	result.state = inspect(machine)
	frame, _ := video_peek(machine, VIDEO_FRAME_OFFSET)
	return result, frame == start + count || phase == .Halted || phase == .Faulted
}

// The palette indices of the displayed raster page, the one cons32_video_compose reads: the
// direct page, or the front page while page flipping is active (spec/devices/mmio-v5.md), as
// video_raster_surface selects it. In lores text mode compose shows no raster, but this still
// gives the 640 x 480 page. The slice aliases device state and is row-major, width bytes a row.
// A Graphics V2 machine has no raster pages at these offsets (they alias V2 state): the slice is
// nil there, and callers report that the layer is not available.
front_raster :: proc(machine: ^Machine) -> (pixels: []byte, width: int) {
	height: int
	width, height = frame_size(machine)
	if machine.config.graphics == cpu.GRAPHICS_V2 {
		return nil, width
	}
	hires := width == cpu.HIRES_WIDTH
	bit := u32(1) << (1 if hires else 0)
	status, _ := video_peek(machine, VIDEO_PAGE_STATUS_OFFSET)
	offset := cpu.HIRES_OFFSET if hires else 0
	if status & bit != 0 {
		front := status >> 4 & bit != 0
		if hires {
			offset = cpu.RASTER_1024_PAGE1_OFFSET if front else cpu.RASTER_1024_PAGE0_OFFSET
		} else {
			offset = cpu.RASTER_640_PAGE1_OFFSET if front else cpu.RASTER_640_PAGE0_OFFSET
		}
	}
	return machine.devices[offset:][:width * height], width
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
