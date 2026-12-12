/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/json"
import "core:testing"
import cpu "cons32:simulator/bindings"

// The Task 2 fixture commits one FILL on a V2 machine; embedded only under `odin test`.
when ODIN_TEST {
	V2_FILL_IMAGE :: #load("../../build/graphics-v2-fill.c32n", []byte)
} else {
	V2_FILL_IMAGE :: []byte{}
}

// A minimum V2 machine after the fixture ran for 4 vertical blanks.
@(private = "file")
fixture_machine :: proc(t: ^testing.T, system: ^Machine) -> bool {
	if !testing.expect(t, init(system, config = V2_MIN_CONFIG)) {
		return false
	}
	if !testing.expect(t, load_native(system, V2_FILL_IMAGE)) {
		destroy(system)
		return false
	}
	_, ok := run_vblanks(system, 4)
	if !testing.expect(t, ok) {
		destroy(system)
		return false
	}
	return true
}

@(test)
gfx2_state_after_fixture :: proc(t: ^testing.T) {
	system: Machine
	if !fixture_machine(t, &system) {
		return
	}
	defer destroy(&system)
	state, ok := inspect_gfx2(&system)
	testing.expect(t, ok)
	testing.expect_value(t, state.frame_state, 0)
	testing.expect_value(t, state.commit_state, 0)
	testing.expect_value(t, state.control, 3)
	testing.expect_value(t, state.deferred, false)
	testing.expect_value(t, state.raster_front, 1)
	testing.expect_value(t, state.scene_front, 0)
	testing.expect_value(t, state.raster_page, 786_432)
	testing.expect_value(t, state.scene_page, 1_572_864)
	testing.expect_value(t, state.scene_width, 640)
	testing.expect_value(t, state.scene_height, 480)
	testing.expect_value(t, state.frame_remaining, 0)
	testing.expect_value(t, state.copy_window, 0)
	testing.expect_value(t, state.commit_seq, 1)
	testing.expect_value(t, state.commit_result, 0)
	testing.expect_value(t, state.frame_commit, 1)
	testing.expect_value(t, state.frame_started, 1)
	testing.expect_value(t, state.frame_published, 1)
	testing.expect_value(t, state.commit_refusals, 0)
	testing.expect_value(t, state.upload_refusals, 0)
	testing.expect_value(t, state.upload_state, 0)
	testing.expect_value(t, state.tram_input, 65_536)
	testing.expect_value(t, state.tram_map, 16_384)
	testing.expect_value(t, state.tram_output, 32_768)
	testing.expect_value(t, state.vram, 16_777_216)
	testing.expect_value(t, state.frame_cost, state.commit_cost)
}

@(test)
video_state_v2 :: proc(t: ^testing.T) {
	system: Machine
	if !fixture_machine(t, &system) {
		return
	}
	defer destroy(&system)
	video := inspect_video(&system)
	expected, _ := inspect_gfx2(&system)
	testing.expect_value(t, video.device, 2)
	testing.expect_value(t, video.width, 1024)
	testing.expect_value(t, video.height, 768)
	testing.expect_value(t, video.frame, 4)
	testing.expect_value(t, video.v2, expected)
	testing.expect_value(t, video.status, 0)
	testing.expect_value(t, video.published, 0)
	testing.expect_value(t, video.sprite_result, 0)
	testing.expect_value(t, video.render_edges, 0)
	testing.expect_value(t, video.blitter, Blitter_State{})
}

@(test)
video_state_v1 :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	video := inspect_video(&system)
	testing.expect_value(t, video.device, 1)
	testing.expect(t, video.v2 == nil)
	_, ok := inspect_gfx2(&system)
	testing.expect(t, !ok)
	data, error := json.marshal(video)
	defer delete(data)
	testing.expect_value(t, error, nil)
	testing.expect(t, !contains(string(data), `"v2"`))
	testing.expect(t, contains(string(data), `"device":1`))
}

@(private = "file")
contains :: proc(text, part: string) -> bool {
	for i in 0 ..= len(text) - len(part) {
		if text[i:][:len(part)] == part {
			return true
		}
	}
	return false
}

@(test)
front_raster_v2 :: proc(t: ^testing.T) {
	system: Machine
	if !fixture_machine(t, &system) {
		return
	}
	defer destroy(&system)
	pixels := make([]byte, 1024 * 768)
	defer delete(pixels)
	width, ok := front_raster(&system, pixels)
	testing.expect(t, ok)
	testing.expect_value(t, width, 1024)
	testing.expect_value(t, pixels[1024 * 5 + 4], 1)
	testing.expect_value(t, pixels[1024 * 5 + 3], 0)
	short := make([]byte, 1024 * 768 - 1)
	defer delete(short)
	short[0] = 0x5a
	_, ok = front_raster(&system, short)
	testing.expect(t, !ok)
	testing.expect_value(t, short[0], 0x5a)
}

// Direct and buffered V1 copies equal the slice the old procedure aliased.
@(test)
front_raster_v1 :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	devices := &system.devices[0]
	for i in 0 ..< 640 * 480 {
		system.devices[i] = byte(i * 7)
	}
	lores := make([]byte, 640 * 480)
	defer delete(lores)
	width, ok := front_raster(&system, lores)
	testing.expect(t, ok)
	testing.expect_value(t, width, 640)
	testing.expect(t, string(lores) == string(system.devices[:640 * 480]))

	signal_reg(t, devices, 0x010, 1)
	for i in 0 ..< 1024 * 768 {
		system.devices[cpu.HIRES_OFFSET + i] = byte(i * 5 + 1)
	}
	hires := make([]byte, 1024 * 768)
	defer delete(hires)
	width, ok = front_raster(&system, hires)
	testing.expect(t, ok)
	testing.expect_value(t, width, 1024)
	testing.expect(t, string(hires) == string(system.devices[cpu.HIRES_OFFSET:][:1024 * 768]))

	signal_buffered(t, devices)
	for i in 0 ..< 1024 * 768 {
		system.devices[cpu.RASTER_1024_PAGE0_OFFSET + i] = byte(i * 3)
		system.devices[cpu.RASTER_1024_PAGE1_OFFSET + i] = byte(i * 11 + 2)
	}
	status, _ := video_peek(&system, VIDEO_PAGE_STATUS_OFFSET)
	testing.expect(t, status & 2 != 0)
	page := cpu.RASTER_1024_PAGE1_OFFSET if status >> 4 & 2 != 0 else cpu.RASTER_1024_PAGE0_OFFSET
	_, ok = front_raster(&system, hires)
	testing.expect(t, ok)
	testing.expect(t, string(hires) == string(system.devices[page:][:1024 * 768]))
}

@(test)
bus_state :: proc(t: ^testing.T) {
	v1: Machine
	if !testing.expect(t, init(&v1)) {
		return
	}
	defer destroy(&v1)
	bus := inspect_io(&v1).bus
	testing.expect_value(t, bus.contract, 8)
	testing.expect_value(t, bus.refresh_age, 0)
	system: Machine
	if !fixture_machine(t, &system) {
		return
	}
	defer destroy(&system)
	bus = inspect_io(&system).bus
	testing.expect_value(t, bus.contract, 9)
	testing.expect(t, bus.refresh_age <= 114)
	testing.expect(t, bus.refresh_edges > 0)
}

@(test)
step_bound_v2 :: proc(t: ^testing.T) {
	system: Machine
	if !fixture_machine(t, &system) {
		return
	}
	defer destroy(&system)
	reset(&system)
	testing.expect(t, load_native(&system, V2_FILL_IMAGE))
	result := step_microinstruction(&system)
	testing.expect(t, result.clocks <= MAX_CLOCKS_PER_MICROINSTRUCTION)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
