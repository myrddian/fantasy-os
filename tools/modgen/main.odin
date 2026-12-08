/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package modgen

import "core:fmt"
import "core:os"

HEADER :: 1084
PATTERN :: 1024

main :: proc() {
	lead := [32]i8{
		0, 25, 49, 71, 90, 106, 117, 125,
		127, 125, 117, 106, 90, 71, 49, 25,
		0, -25, -49, -71, -90, -106, -117, -125,
		-127, -125, -117, -106, -90, -71, -49, -25,
	}
	bass: [64]i8
	for &point, index in bass {
		half := len(bass) / 2
		phase := index % half
		level := i8(90 * min(phase, half - phase, 4) / 4)
		point = level if index < half else -level
	}
	drum: [2048]i8
	noise := u16(0xACE1)
	previous := 0
	for &point, index in drum {
		noise = (noise >> 1) ~ (u16(0 - (noise & 1)) & 0xB400)
		sample := int(noise & 255) - 128
		attack := min(index, 48)
		decay := 255 * (len(drum) - index) / len(drum)
		point = i8((sample + previous) * attack * decay * decay / (2 * 48 * 255 * 255))
		previous = sample
	}

	module: [HEADER + 2 * PATTERN + len(lead) + len(bass) + len(drum)]byte
	copy(module[:20], "Copper Steps")
	instrument(module[:], 0, "Lead", len(lead), len(lead), 35)
	instrument(module[:], 1, "Bass", len(bass), len(bass), 29)
	instrument(module[:], 2, "Drum", len(drum), 2, 28)
	module[950] = 2
	module[953] = 1
	copy(module[1080:1084], "M.K.")
	write_score(module[:])
	sample_start := HEADER + 2 * PATTERN
	copy(module[sample_start:], transmute([]byte)lead[:])
	sample_start += len(lead)
	copy(module[sample_start:], transmute([]byte)bass[:])
	sample_start += len(bass)
	copy(module[sample_start:], transmute([]byte)drum[:])
	count, err := os.write(os.stdout, module[:])
	if err != nil || count != len(module) {
		fmt.eprintln("Could not write the test MOD")
		os.exit(1)
	}
}

instrument :: proc(module: []byte, slot: int, name: string, length, loop, volume: int) {
	record := module[20 + slot * 30:][:30]
	copy(record[:22], name)
	word(record[22:], length / 2)
	record[25] = byte(volume)
	word(record[28:], loop / 2)
}

word :: proc(out: []byte, value: int) {
	out[0] = byte(value >> 8)
	out[1] = byte(value)
}

cell :: proc(module: []byte, pattern, row, channel, sample, period, effect, arg: int) {
	out := module[HEADER + pattern * PATTERN + row * 16 + channel * 4:][:4]
	out[0] = byte(sample & 0x10 | period >> 8)
	out[1] = byte(period)
	out[2] = byte(sample << 4 | effect)
	out[3] = byte(arg)
}

write_score :: proc(module: []byte) {
	melody := [2][8]int{
		{428, 381, 320, 285, 320, 339, 381, 428},
		{339, 320, 285, 254, 285, 320, 381, 428},
	}
	for notes, pattern in melody {
		for note, beat in notes {
			row := beat * 8
			cell(module, pattern, row, 0, 1, note, 0, 0x37)
			cell(module, pattern, row + 2, 0, 0, 0, 4, 0x34)
			cell(module, pattern, row + 4, 0, 0, notes[(beat + 1) % 8], 3, 4)
			cell(module, pattern, row, 1, 2, 214, 0, 0)
			cell(module, pattern, row + 6, 1, 0, 0, 0xA, 2)
			cell(module, pattern, row, 2, 1, 320, 0xC, 18)
			cell(module, pattern, row, 3, 3, 285, 0xE, 0x93)
		}
	}
	cell(module, 0, 0, 1, 2, 214, 0xF, 125)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
