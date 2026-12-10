/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:strings"
import "core:testing"
import cpu "cons32:simulator/bindings"

// The v19 container of a V2 machine (spec/snapshots/format-v19.md): its layout, exact replay
// through it, and the files a V2 machine refuses. Offsets are spelled out so that the tests state
// the format independently.

// A V2 file of a 16 MiB machine with the minimum sizes, and where its payload starts.
@(private = "file")
V2_FILE_BYTES :: 70_051_808
@(private = "file")
V2_PAYLOAD :: 16_956_512
// General register words 25 to 29 of the payload.
@(private = "file")
CONFIG_WORDS_OFFSET :: 33_872_164

// A new machine of the configuration and its image. The caller destroys the machine and deletes
// the image.
@(private = "file")
boot_image :: proc(t: ^testing.T, system: ^Machine, config: Machine_Config) -> []byte {
	if !testing.expect(t, init(system, config = config)) {
		return nil
	}
	snapshot := make([]byte, snapshot_size(system))
	testing.expect(t, save_snapshot(system, snapshot))
	return snapshot
}

@(private = "file")
get_word :: proc(data: []byte, offset: int) -> u32 {
	word, _ := endian.get_u32(data[offset:][:4], .Little)
	return word
}

@(test)
v2_file_layout :: proc(t: ^testing.T) {
	system: Machine
	snapshot := boot_image(t, &system, V2_MIN_CONFIG)
	defer delete(snapshot)
	if snapshot == nil {
		return
	}
	defer destroy(&system)

	testing.expect_value(t, snapshot_size(&system), V2_FILE_BYTES)
	testing.expect_value(t, len(snapshot), V2_FILE_BYTES)
	testing.expect_value(t, string(snapshot[:8]), "C32S\x13\x00\x00\x00")
	expected := [5]u32{2, 65_536, 16_384, 32_768, 16_777_216}
	for value, index in expected {
		testing.expect_value(t, get_word(snapshot, 12 + 4 * index), value)
		testing.expect_value(t, get_word(snapshot, V2_PAYLOAD + CONFIG_WORDS_OFFSET + 4 * index), value)
	}
	contract, _ := endian.get_u64(snapshot[32 + 8 * 6016:][:8], .Little)
	testing.expect_value(t, contract, 9)
	testing.expect(t, string(snapshot[V2_PAYLOAD:]) == string(system.devices))
}

// Stores value at address.
@(private = "file")
put :: proc(b: ^Builder, address, value: u32) {
	lit(b, value)
	lit(b, address)
	op(b, .STORE)
}

@(private = "file")
DONE :: u32(0xd0e)

// The working set of the graphics program besides its frame descriptor, as descriptor slot words
// and list words: COPY of a 64 x 64 VRAM surface at 310000 to one at 320000, FILL of the raster
// back page, and a DRAW of the backdrop program over a 64 x 32 VRAM target at 300000 in four bands
// of 8 rows. A frame of it costs about 20,000 edges.
@(private = "file")
SET_SLOTS :: [?][3]u32 {
	{1, 0, 0x00300000}, {1, 1, 32 << 16 | 64}, {1, 2, 64}, {1, 3, 0x80000003},
	{2, 0, 0x00310000}, {2, 1, 64 << 16 | 64}, {2, 2, 64}, {2, 3, 0x80000003},
	{3, 0, 0x00320000}, {3, 1, 64 << 16 | 64}, {3, 2, 64}, {3, 3, 0x80000003},
	{4, 1, 64 << 16 | 64}, {4, 2, 64}, {4, 3, 0x80001003},
	{32, 1, 0x4c080007}, {32, 3, 0x5c000000},
	{40, 0, 2}, {40, 1, 3}, {40, 6, 64 << 16 | 64},
	{41, 1, 4}, {41, 6, 64 << 16 | 64}, {41, 7, 0x5a},
}
@(private = "file")
SET_LIST :: [?]u32 {
	0x33000028, 0x35000029, 0x11000120, 0x22010001, 8, 0x20020000, 0, 32 << 16 | 64, 0x23000000,
}

// Writes a display set into the working banks, opens an upload of a 64 KiB page of VRAM at 220000
// that the set does not show, commits the set, pushes the page through the copy window, clears
// STOP so that a frame starts at every vertical blank, stores DONE at RESULTS and loops. An upload
// cannot be opened while the commit is VALIDATING, so the OPEN precedes the COMMIT.
@(private = "file")
graphics_program :: proc() -> []byte {
	b: Builder
	pages := [6]u32{0x00000000, 0x000c0000, 0x00180000, 0x001cb000, 480 << 16 | 640, 3}
	for value, index in pages {
		put(&b, 0xf0260000 + 4 * u32(index), value)
	}
	for word in SET_SLOTS {
		put(&b, 0xf0260000 + 64 * word[0] + 4 * word[1], word[2])
	}
	for value, index in SET_LIST {
		put(&b, 0xf0264000 + 4 * u32(index), value)
	}
	put(&b, 0xf005c340, 0x00220000)
	put(&b, 0xf005c344, 65_536)
	put(&b, 0xf005c348, 1)
	put(&b, 0xf005c30c, 1)
	lit(&b, 16_384)
	mark(&b, "push")
	op(&b, .DUP)
	lit(&b, 0xf0270000)
	op(&b, .STORE)
	lit(&b, 1)
	op(&b, .SUB)
	op(&b, .DUP)
	branch(&b, .JZ, "pushed")
	branch(&b, .JMP, "push")
	mark(&b, "pushed")
	op(&b, .DROP)
	put(&b, 0xf005c304, 0)
	put(&b, RESULTS, DONE)
	mark(&b, "idle")
	branch(&b, .JMP, "idle")
	return finish(&b)
}

// Runs exactly edges clock edges.
@(private = "file")
run_edges :: proc(t: ^testing.T, system: ^Machine, edges: int) {
	for left := edges; left > 0; {
		result, ok := run_clocks(system, u32(min(left, MAX_CLOCKS)))
		if !testing.expectf(t, ok && result.clocks > 0, "stopped %v", result.state) {
			return
		}
		left -= int(result.clocks)
	}
}

// Runs the graphics program until it is done and two frames have started.
@(private = "file")
run_graphics :: proc(t: ^testing.T, system: ^Machine) -> bool {
	image := graphics_program()
	defer delete(image)
	if !testing.expect(t, load_native(system, image)) {
		return false
	}
	for edges := 0; edges < 2_000_000; edges += MAX_CLOCKS {
		run_edges(t, system, MAX_CLOCKS)
		done, _ := peek_ram_word(system, RESULTS)
		started, _ := video_peek(system, 0x320)
		if done == DONE && started >= 2 {
			return true
		}
	}
	testing.expect(t, false, "the graphics program did not finish two frames")
	return false
}

@(test)
v2_round_trip :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system, config = V2_MIN_CONFIG)) {
		return
	}
	defer destroy(&system)
	if !run_graphics(t, &system) {
		return
	}
	saved := make([]byte, snapshot_size(&system))
	defer delete(saved)
	first := make([]byte, len(saved))
	defer delete(first)
	second := make([]byte, len(saved))
	defer delete(second)
	// The frames run the committed set: COMMIT_RESULT 0 and FRAME_COMMIT 1.
	result, _ := video_peek(&system, 0x314)
	frame_commit, _ := video_peek(&system, 0x31c)
	testing.expect_value(t, result, 0)
	testing.expect_value(t, frame_commit, 1)
	if !run_to_frame(t, &system) {
		return
	}
	testing.expect(t, save_snapshot(&system, saved))
	vram := saved[V2_PAYLOAD + cpu.DEVICE_V2_BASE_BYTES + 65_536 + 16_384 + 2 * 32_768:]
	testing.expect_value(t, get_word(vram, 0x00220000), 16_384)
	testing.expect_value(t, get_word(vram, 0x00220000 + 65_532), 1)
	// The frame in flight has run its FILL of the raster back page, page 1 (format v19, ruling S9).
	testing.expect_value(t, vram[0x000c0000], 0x5a)
	gfx_words := V2_PAYLOAD + cpu.V2_GFX_WORDS_OFFSET
	testing.expect_value(t, get_word(saved, gfx_words + 4), 1)
	testing.expect(t, get_word(saved, gfx_words + 4 * 13) > 0)

	// 600,000 edges cross at least two vertical blanks, each starting a frame.
	run_edges(t, &system, 600_000)
	testing.expect(t, save_snapshot(&system, first))
	started := get_word(saved, gfx_words + 4 * 10)
	testing.expect(t, get_word(first, gfx_words + 4 * 10) >= started + 2)
	testing.expect(t, restore_snapshot(&system, saved))
	run_edges(t, &system, 600_000)
	testing.expect(t, save_snapshot(&system, second))
	testing.expect(t, string(first) == string(second))
	testing.expect(t, string(first) != string(saved))
}

// Runs until a frame is RUNNING with edges of its cost left.
@(private = "file")
run_to_frame :: proc(t: ^testing.T, system: ^Machine) -> bool {
	for edges := 0; edges < 400_000; edges += 2_000 {
		run_edges(t, system, 2_000)
		status, _ := video_peek(system, 0x308)
		remaining, _ := video_peek(system, 0x32c)
		if status & 3 == 1 && remaining > 0 {
			return true
		}
	}
	testing.expect(t, false, "no frame was RUNNING")
	return false
}

@(private = "file")
expect_mismatch :: proc(t: ^testing.T, system: ^Machine, data: []byte, loc := #caller_location) {
	message := snapshot_config_mismatch(system, data)
	testing.expectf(t, strings.contains(message, "V1"), "no V1 in %q", message, loc = loc)
	testing.expectf(t, strings.contains(message, "V2"), "no V2 in %q", message, loc = loc)
}

@(test)
v2_refusals :: proc(t: ^testing.T) {
	v2, v1: Machine
	snapshot := boot_image(t, &v2, V2_MIN_CONFIG)
	defer delete(snapshot)
	if snapshot == nil {
		return
	}
	defer destroy(&v2)
	v1_image := boot_image(t, &v1, V1_CONFIG)
	defer delete(v1_image)
	if v1_image == nil {
		return
	}
	defer destroy(&v1)
	testing.expect_value(t, snapshot_config_mismatch(&v2, snapshot), "")

	expect_refused(t, &v2, v1_image, "a V1 file on the V2 machine")
	expect_mismatch(t, &v2, v1_image)
	expect_refused(t, &v1, snapshot, "a V2 file on a V1 machine")
	expect_mismatch(t, &v1, snapshot)
	v18 := legacy_snapshot_fixture(v1_image, 18, cpu.DEVICE_BYTES)
	defer delete(v18)
	expect_refused(t, &v2, v18, "a v18 file on the V2 machine")

	refuse_word(t, &v2, snapshot, 28, 33_554_432, "V of 33,554,432")
	endian.put_u32(snapshot[28:][:4], .Little, 33_554_432)
	testing.expect(t, strings.contains(snapshot_config_mismatch(&v2, snapshot), "33554432"))
	endian.put_u32(snapshot[28:][:4], .Little, 16_777_216)
	refuse_word(t, &v2, snapshot, 16, 32_768, "I of 32,768")
	refuse_word(t, &v2, snapshot, 20, 49_152, "M of 49,152")
	refuse_word(t, &v2, snapshot, V2_PAYLOAD + CONFIG_WORDS_OFFSET + 4, 131_072, "payload word 26")
	refuse_word(t, &v2, snapshot, 32 + 8 * 6016, 8, "bus contract 8")
	active_list := V2_PAYLOAD + cpu.V2_BANK_SETS_OFFSET + 2 * cpu.V2_SET_BYTES
	refuse_word(t, &v2, snapshot, active_list, 0x41000000, "active list word 0 of 41000000")
	frame_remaining := V2_PAYLOAD + cpu.V2_GFX_WORDS_OFFSET + 4 * 13
	refuse_word(t, &v2, snapshot, frame_remaining, 1, "FRAME_REMAINING of 1 while IDLE")

	testing.expect(t, restore_snapshot(&v2, snapshot))
}

// A machine created without a configuration is the V1 machine of format v19.
@(test)
v1_default :: proc(t: ^testing.T) {
	implicit, explicit: Machine
	if !testing.expect(t, init(&implicit)) {
		return
	}
	defer destroy(&implicit)
	if !testing.expect(t, init(&explicit, config = V1_CONFIG)) {
		return
	}
	defer destroy(&explicit)
	images: [2][]byte
	for system, index in ([2]^Machine{&implicit, &explicit}) {
		b: Builder
		put(&b, 0x2000, 0xc0de0019)
		op(&b, .HALT)
		state := run_native(t, system, finish(&b))
		testing.expect_value(t, state.phase, cpu.Phase.Halted)
		images[index] = make([]byte, snapshot_size(system))
		testing.expect(t, save_snapshot(system, images[index]))
	}
	defer delete(images[0])
	defer delete(images[1])
	testing.expect_value(t, implicit.config, V1_CONFIG)
	testing.expect_value(t, len(implicit.devices), cpu.DEVICE_BYTES)
	testing.expect_value(t, len(images[0]), 57_250_784)
	testing.expect_value(t, string(images[0][12:16]), "\x01\x00\x00\x00")
	for value in images[0][16:32] {
		testing.expect_value(t, value, 0)
	}
	testing.expect(t, string(images[0]) == string(images[1]))
	testing.expect_value(t, get_word(images[0], 48_224 + 0x2000), 0xc0de0019)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
