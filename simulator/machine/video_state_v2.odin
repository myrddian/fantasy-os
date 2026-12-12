/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

// Graphics V2 registers beyond the ones named in video.odin (spec/devices/mmio-v14.md and
// mmio-v14-upload.md).
@(private = "file")
GFX_COMMIT_SEQ_OFFSET :: 0x310
@(private = "file")
GFX_COMMIT_RESULT_OFFSET :: 0x314
@(private = "file")
GFX_COMMIT_COST_OFFSET :: 0x318
@(private = "file")
GFX_FRAME_COMMIT_OFFSET :: 0x31c
@(private = "file")
GFX_UPLOAD_REMAINING_OFFSET :: 0x350
@(private = "file")
GFX_TRAM_INPUT_SIZE_OFFSET :: 0x360

// The Graphics V2 state a host can see without a guest bus cycle: the sixteen words of
// cons32_gfx_frame and the readable registers (ABI v22, Inspection). Pages are VRAM byte
// addresses. The four sizes are the registers TRAM_INPUT_SIZE to VRAM_SIZE.
Gfx2_State :: struct {
	frame_state, commit_state, control:                    u32,
	deferred:                                              bool,
	raster_front, scene_front, raster_page, scene_page:    u32,
	scene_width, scene_height:                             int,
	frame_cost, frame_remaining, copy_window:              u32,
	commit_seq, commit_result, commit_cost, frame_commit:  u32,
	frame_started, frame_published:                        u32,
	commit_refusals, upload_refusals:                      u32,
	upload_state, upload_level, upload_remaining:          u32,
	drain_edges:                                           u32,
	tram_input, tram_map, tram_output, vram:               u32,
}

// Reads the V2 state, or returns false on a V1 machine. Changes nothing.
inspect_gfx2 :: proc(system: ^Machine) -> (state: Gfx2_State, ok: bool) {
	words: [cpu.GFX_FRAME_WORDS]u32
	if cpu.cons32_gfx_frame(&system.devices[0], &words) == 0 {
		return {}, false
	}
	peek :: proc(system: ^Machine, offset: u32) -> u32 {
		value, _ := video_peek(system, offset)
		return value
	}
	return {
		frame_state = words[0], commit_state = words[1], control = words[2],
		deferred = words[3] != 0,
		raster_front = words[4], scene_front = words[5],
		raster_page = words[6], scene_page = words[7],
		scene_width = int(words[8] & 0xffff), scene_height = int(words[8] >> 16),
		frame_cost = words[9], frame_remaining = words[10], copy_window = words[11],
		upload_state = words[12], upload_level = words[13], drain_edges = words[14],
		commit_seq = peek(system, GFX_COMMIT_SEQ_OFFSET),
		commit_result = peek(system, GFX_COMMIT_RESULT_OFFSET),
		commit_cost = peek(system, GFX_COMMIT_COST_OFFSET),
		frame_commit = peek(system, GFX_FRAME_COMMIT_OFFSET),
		frame_started = peek(system, VIDEO_GFX_STARTED_OFFSET),
		frame_published = peek(system, VIDEO_GFX_PUBLISHED_OFFSET),
		commit_refusals = peek(system, VIDEO_GFX_COMMIT_REFUSALS_OFFSET),
		upload_refusals = peek(system, VIDEO_GFX_UPLOAD_REFUSALS_OFFSET),
		upload_remaining = peek(system, GFX_UPLOAD_REMAINING_OFFSET),
		tram_input = peek(system, GFX_TRAM_INPUT_SIZE_OFFSET),
		tram_map = peek(system, GFX_TRAM_INPUT_SIZE_OFFSET + 4),
		tram_output = peek(system, GFX_TRAM_INPUT_SIZE_OFFSET + 8),
		vram = peek(system, GFX_TRAM_INPUT_SIZE_OFFSET + 12),
	}, true
}
