/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

// Snapshot v14 (spec/snapshots/format-v14.md) holds the glyph plane, and v13 files load with the
// reset glyph state. Offsets are spelled out so that the tests state the format independently.
@(private = "file")
V13_DEVICE_BYTES :: 40_209_280
// Video words 35-40, reserved in v13, hold the glyph registers and their display copies.
@(private = "file")
GLYPH_WORDS_OFFSET :: cpu.VIDEO_OFFSET + 4 * 35
// General register words 22 and 23 are IRQ PENDING and ENABLE.
@(private = "file")
IRQ_ENABLE_OFFSET :: cpu.REGISTER_OFFSET + 4 * 23

// Shows the plane in raster 1 with a few cells, a glyph above the boot font, a transparent cell
// and working registers that differ from the latched copies.
@(private = "file")
show_glyph_plane :: proc(t: ^testing.T, system: ^Machine) {
	rig := Glyph_Rig {
		devices = system.devices,
	}
	glyph_hires(t, &rig, 1)
	glyph_reg(t, &rig, GLYPH_ORIGIN, 8 << 16 | 4)
	glyph_raster_fill(t, &rig, 16, 8, 16)
	glyph := [16]u8{0xff, 0x81, 0x81, 0xff, 0x18, 0x18, 0x3c, 0x7e, 1, 2, 4, 8, 16, 32, 64, 128}
	glyph_bytes(t, &rig, 16 * 300, glyph[:])
	glyph_cell(t, &rig, 0, 0, 65, 15, 1)
	glyph_cell(t, &rig, 1, 0, 300, 9, 2, transparent = true)
	glyph_cell(t, &rig, 127, 47, 66, 3, 4)
	glyph_vblank(&rig)
	glyph_reg(t, &rig, GLYPH_FONT, 1)
	glyph_reg(t, &rig, GLYPH_ORIGIN, 0)
	glyph_reg(t, &rig, GLYPH_CONTROL, 5)
	signal_write(t, &system.devices[0], SIGNAL_ENABLE, 0xff)
}

@(private = "file")
compose_frame :: proc(t: ^testing.T, system: ^Machine, rgb: []byte) {
	width, height: u32
	ok := cpu.cons32_video_compose(&system.devices[0], &rgb[0], u32(len(rgb)), &width, &height)
	testing.expect_value(t, ok, u32(1))
	testing.expect_value(t, width, 1024)
}

@(test)
snapshot_restores_the_composed_glyph_plane :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	show_glyph_plane(t, &system)

	rgb_a, rgb_b := make([]byte, MAX_RGB_BYTES), make([]byte, MAX_RGB_BYTES)
	defer delete(rgb_a)
	defer delete(rgb_b)
	compose_frame(t, &system, rgb_a)
	rig := Glyph_Rig {
		devices = system.devices,
		rgb     = rgb_a,
	}
	testing.expect_value(t, glyph_pixel(&rig, 4, 8), glyph_palette(&rig, 1)) // A clear 'A' pixel.
	testing.expect_value(t, glyph_pixel(&rig, 12, 8), glyph_palette(&rig, 9)) // Glyph 300, row 0.

	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect_value(t, string(snapshot[:8]), "C32S\x12\x00\x00\x00")
	testing.expect_value(t, SNAPSHOT_SIZE, 57_250_700)
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}
	testing.expect(t, string(fork.devices) == string(system.devices))
	compose_frame(t, &fork, rgb_b)
	testing.expect(t, string(rgb_a) == string(rgb_b))
	enable, _ := endian.get_u32(fork.devices[IRQ_ENABLE_OFFSET:][:4], .Little)
	testing.expect_value(t, enable, 0xff)

	// The working registers latch on the next blank in both machines alike.
	glyph_vblank(&rig)
	fork_rig := Glyph_Rig {
		devices = fork.devices,
	}
	glyph_vblank(&fork_rig)
	compose_frame(t, &system, rgb_a)
	compose_frame(t, &fork, rgb_b)
	testing.expect(t, string(rgb_a) == string(rgb_b))
	testing.expect_value(t, glyph_peek(&fork_rig, GLYPH_CONTROL), 5)
}

// A v13 file of the same machine: header 13 and the device payload without the glyph memory.
@(private = "file")
make_v13 :: proc(snapshot: []byte) -> []byte {
	return legacy_snapshot_fixture(snapshot, 13, V13_DEVICE_BYTES)
}

@(test)
v13_snapshot_loads_with_the_reset_glyph_plane :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	rig := Glyph_Rig {
		devices = system.devices,
	}
	glyph_reg(t, &rig, 0x010, 1)
	glyph_raster_fill(t, &rig, 32, 4, 2)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	v13 := make_v13(snapshot)
	defer delete(v13)
	testing.expect_value(t, len(v13) - LEGACY_ROM_END, V13_DEVICE_BYTES)

	// The fork's glyph state differs from reset until the v13 file replaces it.
	show_glyph_plane(t, &fork)
	if !testing.expect(t, restore_snapshot(&fork, v13)) {
		return
	}
	testing.expect(t, string(fork.devices) == string(system.devices))
	font := fork.devices[cpu.GLYPH_RAM_OFFSET:][:cpu.FONT_BYTES]
	testing.expect(t, string(font) == string(fork.devices[cpu.FONT_OFFSET:][:cpu.FONT_BYTES]))
	fork_rig := Glyph_Rig {
		devices = fork.devices,
	}
	testing.expect_value(t, glyph_peek(&fork_rig, GLYPH_CONTROL), 0)
}

@(test)
v13_snapshot_keeps_its_reserved_words :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	v13 := make_v13(snapshot)
	defer delete(v13)
	expected := string(fork.devices)
	devices := v13[LEGACY_ROM_END:]

	// v13 reserved video words 35-40 and IRQ bit 7; a file that sets them was never valid.
	for word in 0..<6 {
		devices[GLYPH_WORDS_OFFSET + 4 * word] = 1
		testing.expectf(t, !restore_snapshot(&fork, v13), "v13 glyph word %d accepted", 35 + word)
		devices[GLYPH_WORDS_OFFSET + 4 * word] = 0
	}
	for offset in ([?]int{IRQ_ENABLE_OFFSET - 4, IRQ_ENABLE_OFFSET}) {
		devices[offset] = 0x80
		testing.expect(t, !restore_snapshot(&fork, v13))
		devices[offset] = 0
	}
	testing.expect(t, !restore_snapshot(&fork, v13[:len(v13) - 1]))
	testing.expect(t, !restore_snapshot(&fork, snapshot[:len(v13)]))
	testing.expect(t, string(fork.devices) == expected)
	testing.expect(t, restore_snapshot(&fork, v13))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
