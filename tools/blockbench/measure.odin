/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package blockbench

// The two measurements: exact guest edges from the block's dispatch to HALT's, and host time on
// the headless batched loop.

import "core:fmt"
import "core:time"
import "cons32:native"
import "cons32:simulator/machine"

EDGE_LIMIT :: 20_000_000
MIB :: 1 << 20

// The edges from each dispatch of the operation to the next dispatch of it or of HALT. A
// 32-unit chunk boundary re-dispatches the operation, so a long block gives several spans.
guest_spans :: proc(system: ^machine.Machine, image: []byte, opcode: native.Opcode) -> (spans: [dynamic]u32, ok: bool) {
	if !machine.load_native(system, image) {
		return
	}
	before := machine.inspect(system)
	previous: u32
	seen := false
	for _ in 0 ..< EDGE_LIMIT {
		after := machine.step_micro(system, 1).state
		if after.native.dispatches != before.native.dispatches {
			ir := native.Opcode(after.native.ir)
			if ir == opcode || ir == .HALT {
				if seen {
					append(&spans, u32(after.clocks) - previous)
				}
				previous, seen = u32(after.clocks), true
			}
		}
		if after.phase == .Halted {
			return spans, seen
		}
		if after.phase == .Faulted {
			return
		}
		before = after
	}
	return
}

// Runs the fixture to HALT with the batched loop and returns the host time of the run only.
host_run :: proc(system: ^machine.Machine, image: []byte) -> (elapsed: time.Duration, ok: bool) {
	if !machine.load_native(system, image) {
		return
	}
	start := time.tick_now()
	for _ in 0 ..< EDGE_LIMIT / machine.MAX_CLOCKS {
		result, ran := machine.run_clocks(system, machine.MAX_CLOCKS)
		if !ran || result.state.phase == .Faulted {
			return
		}
		if result.state.phase == .Halted {
			return time.tick_since(start), true
		}
	}
	return
}

// Host milliseconds for each MiB moved, over enough repeats to move at least one MiB.
host_ms_per_mib :: proc(system: ^machine.Machine, image: []byte, bytes: u32) -> (ms: f64, ok: bool) {
	repeats := max(1, MIB / int(bytes))
	total: time.Duration
	for _ in 0 ..< repeats {
		elapsed := host_run(system, image) or_return
		total += elapsed
	}
	moved := f64(repeats) * f64(bytes) / MIB
	return time.duration_milliseconds(total) / moved, true
}

sum :: proc(spans: []u32) -> (total: u32) {
	for span in spans {
		total += span
	}
	return
}

// Edges per unit between a larger run and a smaller one, or "-" when either run faulted, so a
// faulted run never prints a wrapped difference.
per_unit_text :: proc(more, fewer: u32, ok: bool, units: f64) -> string {
	if !ok || more < fewer {
		return "-"
	}
	return fmt.tprintf("%.2f", f64(more - fewer) / units)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
