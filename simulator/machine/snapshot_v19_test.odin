/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

// The v19 container of a V1 machine (spec/snapshots/format-v19.md): its layout, the files of
// older versions it still reads, and what it refuses.

// A machine whose RAM differs from a new machine's, and its v19 image. The caller destroys the
// machine and deletes the image.
@(private = "file")
v19_image :: proc(t: ^testing.T, system: ^Machine) -> []byte {
	if !testing.expect(t, init(system)) {
		return nil
	}
	testing.expect_value(t, write_memory(system, 0x2000, {0xC0DE0019}, 4), Debug_Error.None)
	snapshot := make([]byte, snapshot_size(system))
	testing.expect(t, save_snapshot(system, snapshot))
	return snapshot
}

@(test)
v19_v1_file :: proc(t: ^testing.T) {
	system: Machine
	snapshot := v19_image(t, &system)
	defer delete(snapshot)
	if snapshot == nil {
		return
	}
	defer destroy(&system)

	testing.expect_value(t, len(snapshot), 57_250_784)
	testing.expect_value(t, string(snapshot[:8]), "C32S\x13\x00\x00\x00")
	testing.expect_value(t, string(snapshot[8:12]), "\x00\x00\x00\x01")
	testing.expect_value(t, string(snapshot[12:16]), "\x01\x00\x00\x00")
	for value in snapshot[16:32] {
		testing.expect_value(t, value, 0)
	}
	// Word 6,016 of the CPU block at 32 is the bus contract, and seven zero words follow it.
	contract, _ := endian.get_u64(snapshot[32 + 8 * 6016:][:8], .Little)
	testing.expect_value(t, contract, 8)
	for value in snapshot[32 + 8 * 6017:48_224] {
		testing.expect_value(t, value, 0)
	}
	testing.expect_value(t, string(snapshot[48_224 + 0x2000:][:4]), "\x19\x00\xde\xc0")
	testing.expect(t, string(snapshot[48_224:][:cpu.RAM_BYTES]) == string(system.ram))
	testing.expect_value(t, len(system.devices), 40_294_272)
	testing.expect(t, string(snapshot[len(snapshot) - 40_294_272:]) == string(system.devices))

	config, ok := snapshot_config(snapshot)
	testing.expect(t, ok)
	testing.expect_value(t, config, V1_CONFIG)
	testing.expect_value(t, config_device_bytes(config), cpu.DEVICE_BYTES)
}

// The same machine as each older host wrote it. The payload of v12 ends before the glyph plane
// and that of v15 before the sequencer device words.
@(test)
legacy_files_restore :: proc(t: ^testing.T) {
	system: Machine
	snapshot := v19_image(t, &system)
	defer delete(snapshot)
	if snapshot == nil {
		return
	}
	defer destroy(&system)
	saved := make([]byte, len(snapshot))
	defer delete(saved)

	Legacy :: struct {
		version:      u8,
		device_bytes: int,
	}
	files := [?]Legacy {
		{12, cpu.GLYPH_MAP_OFFSET},
		{15, cpu.SEQ_DEVICE_OFFSET},
		{16, cpu.DEVICE_BYTES},
		{17, cpu.DEVICE_BYTES},
		{18, cpu.DEVICE_BYTES},
	}
	for file in files {
		fork: Machine
		if !testing.expect(t, init(&fork)) {
			return
		}
		defer destroy(&fork)
		legacy := legacy_snapshot_fixture(snapshot, file.version, file.device_bytes)
		defer delete(legacy)
		original := make([]byte, len(legacy))
		defer delete(original)
		copy(original, legacy)
		config, config_ok := snapshot_config(legacy)
		testing.expect(t, config_ok && config == V1_CONFIG)

		testing.expectf(t, restore_snapshot(&fork, legacy), "v%d refused", file.version)
		testing.expectf(t, string(legacy) == string(original), "v%d file rewritten", file.version)
		testing.expect(t, inspect(&fork) == inspect(&system))
		payload := legacy[len(legacy) - file.device_bytes:]
		ram := legacy[len(legacy) - file.device_bytes - cpu.ROM_BYTES - cpu.RAM_BYTES:][:cpu.RAM_BYTES]
		testing.expectf(t, string(fork.ram) == string(ram), "v%d RAM differs", file.version)
		testing.expectf(
			t,
			string(fork.devices[:file.device_bytes]) == string(payload),
			"v%d payload differs",
			file.version,
		)
		if file.version >= 17 {
			testing.expect(t, save_snapshot(&fork, saved))
			testing.expectf(t, string(saved) == string(snapshot), "v%d saves another image", file.version)
		}
		// An older file with the v19 header layout is not a file of its version.
		legacy[4] = SNAPSHOT_VERSION
		testing.expect(t, !restore_snapshot(&fork, legacy))
	}
}

@(private = "file")
expect_refused :: proc(t: ^testing.T, fork: ^Machine, data: []byte, what: string) {
	before := make([]byte, snapshot_size(fork))
	defer delete(before)
	after := make([]byte, snapshot_size(fork))
	defer delete(after)
	testing.expect(t, save_snapshot(fork, before))
	testing.expectf(t, !restore_snapshot(fork, data), "%s accepted", what)
	testing.expect(t, save_snapshot(fork, after))
	testing.expectf(t, string(before) == string(after), "%s changed the machine", what)
}

// Sets one u32 of the image, expects the refusal and puts the old value back.
@(private = "file")
refuse_word :: proc(t: ^testing.T, fork: ^Machine, data: []byte, offset: int, value: u32, what: string) {
	old, _ := endian.get_u32(data[offset:][:4], .Little)
	endian.put_u32(data[offset:][:4], .Little, value)
	expect_refused(t, fork, data, what)
	endian.put_u32(data[offset:][:4], .Little, old)
}

@(test)
v19_refusals :: proc(t: ^testing.T) {
	system, fork: Machine
	snapshot := v19_image(t, &system)
	defer delete(snapshot)
	if snapshot == nil {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	G :: SNAPSHOT_CONFIG_START
	CONTRACT :: SNAPSHOT_CPU_START + 8 * SNAPSHOT_CPU_CONTRACT_WORD
	// General register word 25, the selection word of the payload: zero in a V1 payload.
	SELECTION :: SNAPSHOT_ROM_END + cpu.REGISTER_OFFSET + 4 * 25

	snapshot[4] = 0x14
	expect_refused(t, &fork, snapshot, "header version 20")
	snapshot[4] = SNAPSHOT_VERSION
	refuse_word(t, &fork, snapshot, G, 0, "G of 0")
	refuse_word(t, &fork, snapshot, G, cpu.GRAPHICS_V2, "G of 2")
	refuse_word(t, &fork, snapshot, G, 3, "G of 3")
	refuse_word(t, &fork, snapshot, G + 4, 65_536, "G of 1 with I of 65,536")
	refuse_word(t, &fork, snapshot, CONTRACT, 9, "bus contract 9")
	refuse_word(t, &fork, snapshot, CONTRACT + 8, 1, "REFRESH_AGE under contract 8")
	refuse_word(t, &fork, snapshot, SELECTION, cpu.GRAPHICS_V1, "selection word 1 in the payload")
	expect_refused(t, &fork, snapshot[:len(snapshot) - 1], "a short file")
	long := make([]byte, len(snapshot) + 1)
	defer delete(long)
	copy(long, snapshot)
	expect_refused(t, &fork, long, "a long file")

	testing.expect(t, restore_snapshot(&fork, snapshot))
	expect_ram(t, &fork, 0x2000, {0xC0DE0019})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
