/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

@(private = "file")
SOUND_BASE :: 0xf005b000

@(private = "file")
write_sound :: proc(builder: ^Builder, offset, value: u32) {
	lit(builder, value)
	lit(builder, SOUND_BASE + offset)
	op(builder, .STORE)
}

@(private = "file")
sound_replay_program :: proc() -> []byte {
	program := Builder{}
	write_sound(&program, 0x000, 0)
	for _ in 0 ..< 8 {
		write_sound(&program, 0x004, 0x40404040)
	}
	for _ in 0 ..< 8 {
		write_sound(&program, 0x004, 0x80808080)
	}
	write_sound(&program, 0x010, 1023) // Filter cutoff.
	write_sound(&program, 0x018, 1)    // Low-pass mode.
	write_sound(&program, 0x104, 32)   // Length.
	write_sound(&program, 0x10c, 32)   // Loop length.
	write_sound(&program, 0x110, 0x10000)
	write_sound(&program, 0x114, 255)
	write_sound(&program, 0x11c, 9)    // Start, routed through the filter.
	write_sound(&program, 0x100, 32)   // Pending set switches to the second sample at the end.
	write_sound(&program, 0x400, 0x100000)
	write_sound(&program, 0x40c, 0x10) // Attack: two frames per step.
	write_sound(&program, 0x410, 0xf0) // Hold full sustain.
	write_sound(&program, 0x414, 255)
	write_sound(&program, 0x418, 255)  // Voice 0 can only reach the right side.
	write_sound(&program, 0x408, 0x41) // Gate on, pulse waveform, default pulse width 0.
	mark(&program, "wait")
	branch(&program, .JMP, "wait")
	return finish(&program)
}

@(test)
snapshot_sound_replay :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	image := sound_replay_program()
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	result, _ := run_clocks(&system, 4096)
	testing.expect_value(t, result.clocks, 4096)
	start, _ := sound_peek(&system, 0x100)
	position, _ := sound_peek(&system, 0x120)
	envelope, _ := sound_peek(&system, 0x420)
	testing.expect_value(t, start, 32)
	testing.expect(t, position > 0 && position < 32)
	testing.expect(t, envelope > 0 && envelope < 255)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	// Sample RAM is the last part of the payload before the video words.
	sample_ram_base := SNAPSHOT_ROM_END + cpu.VIDEO_OFFSET - cpu.SAMPLE_RAM_BYTES
	testing.expect_value(t, snapshot[sample_ram_base], 0x40)
	testing.expect_value(t, snapshot[sample_ram_base + 32], 0x80)
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}
	startup_audio, restored_audio: [11 * SAMPLE_CHANNELS]i16
	testing.expect_value(t, read_audio(&system, startup_audio[:]), 11)
	testing.expect_value(t, read_audio(&fork, restored_audio[:]), 11)
	testing.expect(t, startup_audio == restored_audio)
	// Only the filter contributes to the left side, so its latest output must be nonzero.
	testing.expect(t, startup_audio[10 * SAMPLE_CHANNELS] != 0)

	// 2,000 frames at 44.1 kHz take 725,624 edges when rounded up.
	for remaining := u32(725_624); remaining > 0; {
		step := min(remaining, MAX_CLOCKS)
		expected := scalar_budget(&system, step)
		actual, _ := run_clocks(&fork, step)
		if !testing.expect(t, expected.clocks == u64(step) && actual == expected) {
			return
		}
		remaining -= step
	}
	expected, actual: [2000 * SAMPLE_CHANNELS]i16
	testing.expect_value(t, read_audio(&system, expected[:]), 2000)
	testing.expect_value(t, read_audio(&fork, actual[:]), 2000)
	testing.expect(t, expected == actual)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
