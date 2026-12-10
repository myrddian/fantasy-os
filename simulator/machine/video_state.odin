/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

Copper_Selection :: struct {
	enabled: bool,
	bank:    u32,
}

Copper_State :: struct {
	working, effective: Copper_Selection,
	bad_list:           bool,
	bad_entry:          u32, // Index of the first rejected entry when bad_list is set.
}

Raster_Page_State :: struct {
	requested, active, flip_pending: bool,
	front_page, flips:                u32,
}

Blitter_State :: struct {
	busy:                     bool,
	result, edges, remaining: u32,
}

// On a Graphics V2 machine the V1-only fields (status, published, sprite_result, render_edges,
// scene_copper, both raster page states and blitter) are zero and v2 holds the V2 state.
Video_State :: struct {
	device:                                  u32, // 1 or 2
	v2:                                      Maybe(Gfx2_State) `json:"v2,omitempty"`,
	width, height:                           int,
	status, frame, published, sprite_result: u32,
	render_edges:                            u32,
	scene_copper, display_copper:             Copper_State,
	raster_640, raster_1024:                  Raster_Page_State,
	blitter:                                  Blitter_State,
}

// Side-effect-free view of the readable video registers, shared by the debugger and MCP.
inspect_video :: proc(system: ^Machine) -> Video_State {
	width, height := frame_size(system)
	if v2, ok := inspect_gfx2(system); ok {
		frame, _ := video_peek(system, VIDEO_FRAME_OFFSET)
		display_working, _ := video_peek(system, 0x09c)
		display_status, _ := video_peek(system, 0x0a0)
		return {
			device = 2, v2 = v2, width = width, height = height, frame = frame,
			display_copper = copper_state(display_working, display_status),
		}
	}
	status, _ := video_peek(system, VIDEO_STATUS_OFFSET)
	frame, _ := video_peek(system, VIDEO_FRAME_OFFSET)
	published, _ := video_peek(system, VIDEO_PUBLISHED_OFFSET)
	sprite_result, _ := video_peek(system, VIDEO_SPRITE_RESULT_OFFSET)
	render_edges, _ := video_peek(system, VIDEO_RENDER_EDGES_OFFSET)

	// Register offsets and fields from spec/devices/mmio-v5.md.
	scene_working, _ := video_peek(system, 0x094)
	scene_status, _ := video_peek(system, 0x098)
	display_working, _ := video_peek(system, 0x09c)
	display_status, _ := video_peek(system, 0x0a0)
	page_control, _ := video_peek(system, 0x0a4)
	page_status, _ := video_peek(system, VIDEO_PAGE_STATUS_OFFSET)
	flips_640, _ := video_peek(system, 0x0b4)
	flips_1024, _ := video_peek(system, 0x0b8)
	blit_status, _ := video_peek(system, 0x0c0)
	blit_edges, _ := video_peek(system, 0x0c8)
	blit_remaining, _ := video_peek(system, 0x0cc)
	return {
		device = 1, width = width, height = height,
		status = status, frame = frame, published = published,
		sprite_result = sprite_result, render_edges = render_edges,
		scene_copper = copper_state(scene_working, scene_status),
		display_copper = copper_state(display_working, display_status),
		raster_640 = raster_page_state(page_control, page_status, flips_640, 0),
		raster_1024 = raster_page_state(page_control, page_status, flips_1024, 1),
		blitter = {
			busy = blit_status & 1 != 0, result = blit_status >> 4 & 15,
			edges = blit_edges, remaining = blit_remaining,
		},
	}
}

@(private = "file")
copper_state :: proc(working, status: u32) -> Copper_State {
	return {
		working = {working & 1 != 0, working >> 1 & 1},
		effective = {status & 1 != 0, status >> 1 & 1},
		bad_list = status & 0x100 != 0,
		bad_entry = status >> 16 & 0x3ff,
	}
}

@(private = "file")
raster_page_state :: proc(control, status, flips, bit: u32) -> Raster_Page_State {
	return {
		requested = control & (1 << bit) != 0,
		active = status & (1 << bit) != 0,
		flip_pending = status & (1 << (8 + bit)) != 0,
		front_page = status >> (4 + bit) & 1,
		flips = flips,
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
