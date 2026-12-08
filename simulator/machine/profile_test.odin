/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:testing"

@(test)
profile_mid_instruction_window_and_freeze :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 5)
	lit(&b, 6)
	op(&b, .ULT, .HALT) // 5 < 6 takes all three microwords
	load_packed(t, &system, &b)
	first := step_native(&system)
	testing.expect_value(t, first.state.clocks, 39)
	testing.expect(t, profile_start(&system, {mode = .Exact}))
	step_native(&system)
	step_native(&system)
	_, moved := run_clocks(&system, 1)
	testing.expect(t, moved)
	testing.expect(t, profile_stop(&system))

	// Freeze one edge into the three-microword ULT. HALT is admitted on edge 48.
	finish, reason := run_until(&system, 1000)
	testing.expect_value(t, reason, Stop_Reason.Halted)
	testing.expect_value(t, finish.state.clocks, 49)
	rows: [PROFILE_OPCODE_COUNT]Profile_Row
	report, ok := profile_read(&system, 0, rows[:])
	if !testing.expect(t, ok && len(report.opcodes) == 2) {
		return
	}
	testing.expect(t, !report.active)
	testing.expect_value(t, report.start_clock, 39)
	testing.expect_value(t, report.end_clock, 46)
	testing.expect_value(t, report.leading_clocks, 3)
	testing.expect_value(t, report.attributed_clocks, 3)
	testing.expect_value(t, report.trailing_clocks, 1)
	opcode, present := report.trailing_opcode.(u32)
	testing.expect(t, present && opcode == 0x0b)
	testing.expect_value(t, report.opcodes[0], Profile_Row{1, "LIT", 1, 1, 3})
	testing.expect_value(t, report.opcodes[1], Profile_Row{0x0b, "ULT", 1, 0, 0})
}

@(test)
profile_is_absent_from_snapshots :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	size := snapshot_size(&system)
	before := make([]byte, size)
	during := make([]byte, size)
	defer delete(before)
	defer delete(during)
	testing.expect(t, save_snapshot(&system, before))
	testing.expect(t, profile_start(&system, {mode = .Exact}))
	testing.expect(t, save_snapshot(&system, during))
	testing.expect(t, bytes.equal(before, during))

	result, _ := run_clocks(&system, 3)
	testing.expect_value(t, result.state.clocks, 3)
	testing.expect(t, !restore_snapshot(&system, during[:size - 1]))
	rows: [1]Profile_Row
	report, ok := profile_read(&system, 0, rows[:])
	testing.expect(t, ok && report.active && report.end_clock == 3 && report.leading_clocks == 3)
	testing.expect(t, restore_snapshot(&system, before))
	_, ok = profile_read(&system, 0, rows[:])
	testing.expect(t, !ok)
	testing.expect(t, profile_start(&system, {mode = .Exact}))
	testing.expect(t, reset(&system))
	_, ok = profile_read(&system, 0, rows[:])
	testing.expect(t, !ok)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
