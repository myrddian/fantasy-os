/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:fmt"
import cpu "cons32:simulator/bindings"

// The command-line spelling of a machine configuration, shared by every host (Graphics V2
// Stage 6 rulings N1 and N2): --graphics v1|v2 and, with v2, four optional sizes that default to
// the guaranteed minimums. A tool forwards these five names here and keeps no private parser.

CONFIG_OPTIONS :: [5]string{"--graphics", "--tram-input-kib", "--tram-map-kib", "--tram-output-kib", "--vram-mib"}

CONFIG_USAGE :: "[--graphics v1|v2 [--tram-input-kib N] [--tram-map-kib N] [--tram-output-kib N] [--vram-mib N]]"

// The sizes of the differential run against the oracle (LIBGFX v3, Residency and capacity).
ORACLE_CONFIG :: Machine_Config {
	graphics    = cpu.GRAPHICS_V2,
	tram_input  = 524_288,
	tram_map    = 65_536,
	tram_output = 32_768,
	vram        = 16_777_216,
}

// The options seen so far. seen follows CONFIG_OPTIONS; a size not seen is filled at the end.
Config_Parse :: struct {
	config: Machine_Config,
	seen:   [5]bool,
}

@(private = "file")
GRAPHICS_OPTION :: 0

// Unit in bytes and the inclusive range in that unit, per size option (peripherals v14).
@(private = "file")
Size_Range :: struct {
	unit, low, high: u64,
}

@(private = "file")
SIZE_RANGES :: [5]Size_Range{{}, {1024, 64, 1024}, {1024, 16, 256}, {1024, 32, 256}, {1_048_576, 16, 256}}

config_option_name :: proc(arg: string) -> bool {
	for name in CONFIG_OPTIONS {
		if arg == name {
			return true
		}
	}
	return false
}

@(private = "file")
option_index :: proc(name: string) -> int {
	for known, index in CONFIG_OPTIONS {
		if name == known {
			return index
		}
	}
	return -1
}

// Applies one option. Returns "" or a usage message naming the option; the parse is unchanged
// on a message.
config_option :: proc(parse: ^Config_Parse, name, value: string) -> string {
	index := option_index(name)
	switch {
	case index < 0:
		return fmt.tprintf("%s is not a configuration option", name)
	case parse.seen[index]:
		return fmt.tprintf("%s may be given only once", name)
	case index == GRAPHICS_OPTION:
		return graphics_option(parse, value)
	}
	return size_option(parse, index, value)
}

@(private = "file")
graphics_option :: proc(parse: ^Config_Parse, value: string) -> string {
	switch value {
	case "v1":
		parse.config.graphics = cpu.GRAPHICS_V1
	case "v2":
		parse.config.graphics = cpu.GRAPHICS_V2
	case:
		return fmt.tprintf("--graphics takes v1 or v2, not \"%s\"", value)
	}
	parse.seen[GRAPHICS_OPTION] = true
	return ""
}

// A decimal count of at most 2^32 with no sign, space or suffix.
@(private = "file")
parse_count :: proc(value: string) -> (count: u64, ok: bool) {
	if value == "" || len(value) > 10 {
		return 0, false
	}
	for digit in transmute([]byte)value {
		if digit < '0' || digit > '9' {
			return 0, false
		}
		count = count * 10 + u64(digit - '0')
	}
	return count, count <= 1 << 32
}

@(private = "file")
size_option :: proc(parse: ^Config_Parse, index: int, value: string) -> string {
	names, ranges := CONFIG_OPTIONS, SIZE_RANGES
	name, range := names[index], ranges[index]
	count, ok := parse_count(value)
	if !ok || count < range.low || count > range.high || count & (count - 1) != 0 {
		return fmt.tprintf(
			"%s takes a power of two from %d to %d, not \"%s\"",
			name,
			range.low,
			range.high,
			value,
		)
	}
	bytes := u32(count * range.unit)
	switch index {
	case 1:
		parse.config.tram_input = bytes
	case 2:
		parse.config.tram_map = bytes
	case 3:
		parse.config.tram_output = bytes
	case 4:
		parse.config.vram = bytes
	}
	parse.seen[index] = true
	return ""
}

// The configuration the options describe, with the minimums for any V2 size not named, or a
// usage message. Nothing is allocated, so a refusal precedes any machine.
config_finish :: proc(parse: Config_Parse) -> (Machine_Config, string) {
	v2 := parse.seen[GRAPHICS_OPTION] && parse.config.graphics == cpu.GRAPHICS_V2
	names := CONFIG_OPTIONS
	for index in 1 ..< len(names) {
		if parse.seen[index] && !v2 {
			return V1_CONFIG, fmt.tprintf("%s needs --graphics v2", names[index])
		}
	}
	if !v2 {
		return V1_CONFIG, ""
	}
	config := V2_MIN_CONFIG
	if parse.seen[1] {
		config.tram_input = parse.config.tram_input
	}
	if parse.seen[2] {
		config.tram_map = parse.config.tram_map
	}
	if parse.seen[3] {
		config.tram_output = parse.config.tram_output
	}
	if parse.seen[4] {
		config.vram = parse.config.vram
	}
	if config_device_bytes(config) == 0 {
		return V1_CONFIG, "the Graphics V2 sizes are not a valid configuration"
	}
	return config, ""
}

// Whether --graphics was given, which restore uses to choose between the file and the options
// (Stage 6 ruling N3).
config_explicit :: proc(parse: Config_Parse) -> bool {
	return parse.seen[GRAPHICS_OPTION]
}

// "v1", or "v2 tram 64/16/32 KiB vram 16 MiB".
config_text :: proc(config: Machine_Config, allocator := context.temp_allocator) -> string {
	if config.graphics != cpu.GRAPHICS_V2 {
		return "v1"
	}
	return fmt.aprintf(
		"v2 tram %d/%d/%d KiB vram %d MiB",
		config.tram_input / 1024,
		config.tram_map / 1024,
		config.tram_output / 1024,
		config.vram / 1_048_576,
		allocator = allocator,
	)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
