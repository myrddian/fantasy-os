/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

// The machine configuration (config.odin) in snapshot format v19 (spec/snapshots/format-v19.md,
// File layout): the graphics selection G and the sizes I, M, O and V, five words after R in the
// header, and general register words 25 to 29 of the device payload.

// File offset of G. I, M, O and V follow it, and the CPU block follows V.
SNAPSHOT_CONFIG_START :: 12
@(private = "file")
CONFIG_WORDS :: 5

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
