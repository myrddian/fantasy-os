/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

// The machine configuration of snapshot format v19 (spec/snapshots/format-v19.md, File layout):
// the graphics selection G and the sizes I, M, O and V, five words after R in the header, and the
// sizes they give.

// File offset of G. I, M, O and V follow it, and the CPU block follows V.
SNAPSHOT_CONFIG_START :: 12
@(private = "file")
CONFIG_WORDS :: 5

Machine_Config :: struct {
	// cpu.GRAPHICS_V1 or cpu.GRAPHICS_V2.
	graphics:    u32,
	// Bytes of input TRAM, map RAM, each output band buffer and VRAM. All zero for V1.
	tram_input:  u32,
	tram_map:    u32,
	tram_output: u32,
	vram:        u32,
}

V1_CONFIG :: Machine_Config{graphics = cpu.GRAPHICS_V1}

// The size of the device array for a configuration, or 0 when the configuration is not valid.
config_device_bytes :: proc(config: Machine_Config) -> int {
	return int(
		cpu.cons32_devices_bytes(
			config.graphics,
			config.tram_input,
			config.tram_map,
			config.tram_output,
			config.vram,
		),
	)
}

// The configuration a snapshot states, from its first bytes. A file older than v19 holds a V1
// machine and has no configuration words. False when the data is too short or the configuration
// is not one a machine can have. The caller checks the header.
snapshot_config :: proc(data: []byte) -> (Machine_Config, bool) {
	if len(data) < len(SNAPSHOT_HEADER) {
		return {}, false
	}
	if data[4] < SNAPSHOT_VERSION {
		return V1_CONFIG, true
	}
	if len(data) < SNAPSHOT_CONFIG_START + 4 * CONFIG_WORDS {
		return {}, false
	}
	words: [CONFIG_WORDS]u32
	for &word, index in words {
		word, _ = endian.get_u32(data[SNAPSHOT_CONFIG_START + 4 * index:][:4], .Little)
	}
	config := config_from_words(words)
	return config, config_device_bytes(config) != 0
}

// Writes G, I, M, O and V into a v19 header.
@(private)
put_snapshot_config :: proc(data: []byte, config: Machine_Config) {
	words := [CONFIG_WORDS]u32 {
		config.graphics,
		config.tram_input,
		config.tram_map,
		config.tram_output,
		config.vram,
	}
	for word, index in words {
		endian.put_u32(data[SNAPSHOT_CONFIG_START + 4 * index:][:4], .Little, word)
	}
}

// The configuration a device payload states in general register words 25 to 29, where zero words
// mean V1. False when the words are not a stored configuration.
@(private)
device_config :: proc(devices: []byte) -> (Machine_Config, bool) {
	words: [CONFIG_WORDS]u32
	if len(devices) < cpu.DEVICE_V2_BASE_BYTES || cpu.cons32_devices_config(&devices[0], &words) == 0 {
		return {}, false
	}
	return config_from_words(words), true
}

@(private = "file")
config_from_words :: proc(words: [CONFIG_WORDS]u32) -> Machine_Config {
	return {
		graphics = words[0],
		tram_input = words[1],
		tram_map = words[2],
		tram_output = words[3],
		vram = words[4],
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
