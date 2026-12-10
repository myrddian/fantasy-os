/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package emulatorbench

import "core:fmt"
import "core:os"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// CONS32_EMULATOR_GRAPHICS picks the device the bench machines have (Graphics V2 Stage 6 ruling
// N10). Unset or v1 is today's bench. v2 creates ORACLE_CONFIG machines, whose published-frame
// counter is FRAME_PUBLISHED. Any other value is a usage error.
V2_NEEDS_DRIVER :: "V2 workloads need the LIBGFX V2 driver (Stage 7)"

bench_config :: proc() -> (machine.Machine_Config, bool) {
	value := os.get_env("CONS32_EMULATOR_GRAPHICS", context.temp_allocator)
	switch value {
	case "", "v1":
		return machine.V1_CONFIG, true
	case "v2":
		return machine.ORACLE_CONFIG, true
	}
	fmt.eprintfln("CONS32_EMULATOR_GRAPHICS must be v1 or v2, not %q", value)
	return {}, false
}

// The counter that proves a workload is publishing frames: V1 SCENES_PUBLISHED, V2 FRAME_PUBLISHED.
published_count :: proc(system: ^machine.Machine) -> u32 {
	offset := u32(machine.VIDEO_PUBLISHED_OFFSET)
	if is_v2(system.config) {
		offset = machine.VIDEO_GFX_PUBLISHED_OFFSET
	}
	value, _ := machine.video_peek(system, offset)
	return value
}

is_v2 :: proc(config: machine.Machine_Config) -> bool {
	return config.graphics == cpu.GRAPHICS_V2
}
