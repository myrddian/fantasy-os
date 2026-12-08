/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package emulatorbench

import "core:fmt"
import "core:os"
import "cons32:simulator/machine"

// CONS32_EMULATOR_DEBUG measures the machine as a debugger or profiler drives it. Unset, the
// bench runs frames as the desktop does with no debugger attached.
Debug_Mode :: enum {
	None,
	Breakpoint, // run_until each frame's clocks, as the desktop debugger does, with one breakpoint
	Profile, // the default sampled profile running across the measurement
	Exact_Profile, // the exact per-dispatch profile running across the measurement
}

// An even address in RAM that no workload executes, so the breakpoint never stops the run.
UNUSED_BREAKPOINT :: 0x00fffffe
// One 60 Hz frame of the 16 MHz clock, the desktop's per-frame budget.
FRAME_CLOCKS :: 266_667

debug_mode :: proc() -> (Debug_Mode, bool) {
	switch os.get_env("CONS32_EMULATOR_DEBUG", context.temp_allocator) {
	case "":
		return .None, true
	case "breakpoint":
		return .Breakpoint, true
	case "profile":
		return .Profile, true
	case "exact-profile":
		return .Exact_Profile, true
	}
	fmt.eprintln("CONS32_EMULATOR_DEBUG must be breakpoint, profile or exact-profile")
	return .None, false
}

// Prepares the warmed machine for the measurement.
start_debug :: proc(system: ^machine.Machine, mode: Debug_Mode) -> bool {
	switch mode {
	case .None:
	case .Breakpoint:
		return machine.set_breakpoint(system, UNUSED_BREAKPOINT)
	case .Profile:
		return machine.profile_start(system)
	case .Exact_Profile:
		return machine.profile_start(system, {mode = .Exact})
	}
	return true
}

// One measured step: a vblank, or a frame's clocks through run_until.
measure_step :: proc(system: ^machine.Machine, mode: Debug_Mode) -> (machine.Run_Result, bool) {
	if mode != .Breakpoint {
		return machine.run_vblanks(system, 1)
	}
	result, reason := machine.run_until(system, FRAME_CLOCKS)
	return result, reason == .Budget
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
