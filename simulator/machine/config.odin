/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:fmt"
import cpu "cons32:simulator/bindings"

// The machine configuration of C/Odin ABI v22 (spec/abi/c-odin-v22.md, Creating a machine): the
// graphics selection and the four sizes of the V2 device. A machine is given one at init and
// keeps it for life; snapshot format v19 records it after R.

Machine_Config :: struct {
	// cpu.GRAPHICS_V1 or cpu.GRAPHICS_V2.
	graphics:    u32,
	// Bytes of input TRAM, map RAM, each output band buffer and VRAM. All zero for V1.
	tram_input:  u32,
	tram_map:    u32,
	tram_output: u32,
	vram:        u32,
}

// The default of every host until the cut-over (ABI v22 ruling A3).
V1_CONFIG :: Machine_Config{graphics = cpu.GRAPHICS_V1}

// A V2 machine with the guaranteed minimum sizes of peripherals v14.
V2_MIN_CONFIG :: Machine_Config {
	graphics    = cpu.GRAPHICS_V2,
	tram_input  = 65_536,
	tram_map    = 16_384,
	tram_output = 32_768,
	vram        = 16_777_216,
}

// The size of the device array for a configuration, or 0 when the configuration is not valid.
// Every device array length comes from here, never from cpu.DEVICE_BYTES (ABI v22 ruling A7).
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

// The CPU bus contract a configuration needs: 9 with Graphics V2 and 8 otherwise.
config_bus_contract :: proc(config: Machine_Config) -> u32 {
	return 9 if config.graphics == cpu.GRAPHICS_V2 else 8
}

// Names the selection and, for V2, the sizes. Allocated with context.temp_allocator.
config_name :: proc(config: Machine_Config) -> string {
	if config.graphics != cpu.GRAPHICS_V2 {
		return fmt.tprintf("V1")
	}
	return fmt.tprintf(
		"V2 with %d bytes of input TRAM, %d of map RAM, %d per band buffer and %d of VRAM",
		config.tram_input,
		config.tram_map,
		config.tram_output,
		config.vram,
	)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
