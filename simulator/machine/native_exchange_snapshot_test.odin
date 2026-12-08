/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import "cons32:native"
import cpu "cons32:simulator/bindings"

// A snapshot at every edge of a near XCH 7 that fills depths 4 to 7 restores to a machine
// that completes identically, with the same stack.
@(test)
exchange_snapshot_mid_fill :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) || !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&system)
	defer destroy(&fork)

	b: Builder
	for index in 0 ..< u32(70) {
		lit(&b, 1000 + index)
	}
	for _ in 0 ..< 60 {
		op(&b, .DROP)
	}
	raw_slots(&b, u16(native.Opcode.XCH) | 7 << 8)
	record(&b, 10)
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	snapshots := 0
	for edge in 0 ..< 5000 {
		result, _ := run_clocks(&system, 1)
		state := result.state
		if state.phase == .Halted {
			break
		}
		if state.native.ir != u32(native.Opcode.XCH) {
			continue
		}
		testing.expect(t, save_snapshot(&system, snapshot))
		testing.expect(t, restore_snapshot(&fork, snapshot))
		testing.expectf(t, inspect(&fork) == state, "edge %d restores differently", edge)
		expected, _ := run_clocks(&system, 2000)
		actual, _ := run_clocks(&fork, 2000)
		testing.expectf(t, expected == actual, "edge %d completes differently", edge)
		testing.expect_value(t, actual.state.phase, cpu.Phase.Halted)
		expect_ram(t, &fork, RESULTS, {1002, 1008, 1007, 1006, 1005, 1004, 1003, 1009, 1001, 1000})
		testing.expect(t, restore_snapshot(&system, snapshot))
		snapshots += 1
	}
	testing.expectf(t, snapshots >= 8, "%d snapshots", snapshots) // four fills of 2 or 3 edges each
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
