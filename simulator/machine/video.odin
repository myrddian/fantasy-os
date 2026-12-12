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

// The offsets from VIDEO_STATUS_OFFSET to VIDEO_RENDER_EDGES_OFFSET, VIDEO_PAGE_STATUS_OFFSET
// and the other V1 names below are V1-only: on a Graphics V2 array they alias V2 state. FRAME,
// RASTER and the Graphics V2 page offsets are live on a V2 machine.
VIDEO_STATUS_OFFSET :: 0x000
VIDEO_FRAME_OFFSET :: 0x008
VIDEO_PUBLISHED_OFFSET :: 0x00c
VIDEO_PAGE_STATUS_OFFSET :: 0x0a8 // active pages in bits 1:0, front pages in bits 5:4 (mmio-v5.md)
RASTER_OFFSET :: 0x010
VIDEO_SPRITE_RESULT_OFFSET :: 0x01c
VIDEO_SPRITE_SAMPLES_OFFSET :: 0x020
VIDEO_RENDER_EDGES_OFFSET :: 0x024
MAX_VBLANKS :: 100_000

// Graphics V2 register offsets (spec/devices/mmio-v14.md, Graphics V2 page).
VIDEO_GFX_STARTED_OFFSET :: 0x320
VIDEO_GFX_PUBLISHED_OFFSET :: 0x324
VIDEO_GFX_FRAME_COST_OFFSET :: 0x328
VIDEO_GFX_COMMIT_REFUSALS_OFFSET :: 0x330
VIDEO_GFX_UPLOAD_REFUSALS_OFFSET :: 0x334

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

// Copies the palette indices of the displayed raster page, the one cons32_video_compose reads,
// into pixels: row-major, width bytes a row, width x height bytes. On V1 that is the direct page,
// or the front page while page flipping is active (spec/devices/mmio-v5.md), as
// video_raster_surface selects it; in lores text mode compose shows no raster, but this still
// gives the 640 x 480 page. On V2 the bytes come from VRAM at the displayed raster page that
// cons32_gfx_frame reports (Stage 6 ruling N6). Returns false and leaves pixels unchanged when
// pixels is shorter than width x height.
front_raster :: proc(machine: ^Machine, pixels: []byte) -> (width: int, ok: bool) {
	height: int
	width, height = frame_size(machine)
	count := width * height
	if len(pixels) < count {
		return width, false
	}
	if machine.config.graphics == cpu.GRAPHICS_V2 {
		words: [cpu.GFX_FRAME_WORDS]u32
		if cpu.cons32_gfx_frame(&machine.devices[0], &words) == 0 {
			return width, false
		}
		return width, cpu.cons32_gfx_read(&machine.devices[0], 0, words[6], &pixels[0], u32(count)) != 0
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
	copy(pixels, machine.devices[offset:][:count])
	return width, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
