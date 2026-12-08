/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "core:testing"
import "cons32:simulator/machine"

// Pending targets (target.odin) on the wait fixture, whose CALLI'd routine returns only after
// console input: step_over returns at once, advance runs toward the return frame by frame, and
// pause cancels it.

@(private)
open_wait :: proc(t: ^testing.T, system: ^machine.Machine, loc := #caller_location) -> (Debug_View, bool) {
	if !open_image(t, system, fixture("wait"), loc = loc) {
		return {}, false
	}
	v := make_view(system)
	testing.expect_value(t, v.version, 6, loc = loc)
	testing.expect_value(t, step(&v, 2), Stop.None, loc = loc)
	testing.expect_value(t, pc(&v), 0x06, loc = loc) // CALLI
	return v, true
}

@(test)
step_over_a_waiting_call_does_not_block :: proc(t: ^testing.T) {
	system: machine.Machine
	v, ok := open_wait(t, &system)
	defer machine.destroy(&system)
	defer destroy(&v)
	if !ok {
		return
	}

	before := cpu(&v).state.clocks
	testing.expect_value(t, step_over(&v), Stop.Running)
	testing.expect_value(t, cpu(&v).state.clocks, before)
	testing.expect(t, pending(&v) && !v.paused)
	testing.expect(t, !has_breakpoint(&v, 0x08)) // the temporary breakpoint is not the user's
	for _ in 0..<5 {
		testing.expect_value(t, advance(&v, 10_000), Stop.Budget)
		testing.expect(t, pending(&v))
	}
	testing.expect(t, cpu(&v).state.clocks >= before + 50_000)

	// Input lets the call return, at the instruction after the CALLI.
	machine.push_key(&system, machine.SCANCODE_RETURN, true)
	testing.expect_value(t, settle(&v, .Running), Stop.None)
	testing.expect_value(t, pc(&v), 0x08)
	testing.expect(t, v.paused && !pending(&v))
	testing.expect_value(t, system.breakpoints.count, 0)
}

@(test)
pause_cancels_a_pending_step_over :: proc(t: ^testing.T) {
	system: machine.Machine
	v, ok := open_wait(t, &system)
	defer machine.destroy(&system)
	defer destroy(&v)
	if !ok {
		return
	}

	testing.expect_value(t, step_over(&v), Stop.Running)
	testing.expect_value(t, advance(&v, 10_007), Stop.Budget)
	pause(&v)
	testing.expect(t, v.paused && !pending(&v))
	testing.expect_value(t, system.breakpoints.count, 0)
	at := cpu(&v).state.native.ir_address
	testing.expect(t, at >= 0x0A && at <= 0x12)
	testing.expect_value(t, advance(&v, 10_000), Stop.Paused)

	// A resumed view without a target runs freely and does not stop at the old return address.
	resume(&v)
	testing.expect_value(t, advance(&v, 10_000), Stop.Budget)
	machine.push_key(&system, machine.SCANCODE_RETURN, true)
	testing.expect_value(t, advance(&v, 10_000), Stop.Halted)
}

@(test)
user_breakpoints_survive_a_target :: proc(t: ^testing.T) {
	system: machine.Machine
	v, ok := open_wait(t, &system)
	defer machine.destroy(&system)
	defer destroy(&v)
	if !ok {
		return
	}

	// A user breakpoint at the return address is neither added nor removed by the target, and
	// one set on a temporary breakpoint while the target runs stays after it.
	testing.expect(t, set_breakpoint(&v, 0x08))
	testing.expect_value(t, step_over(&v), Stop.Running)
	testing.expect(t, clear_breakpoint(&v, 0x08))
	testing.expect(t, !has_breakpoint(&v, 0x08))
	testing.expect(t, set_breakpoint(&v, 0x08))
	machine.push_key(&system, machine.SCANCODE_RETURN, true)
	testing.expect_value(t, settle(&v, .Running), Stop.None)
	testing.expect(t, has_breakpoint(&v, 0x08))
	testing.expect_value(t, system.breakpoints.count, 1)

	// Cleared while the target runs, it still ends the target and then is gone.
	fresh: machine.Machine
	w, fresh_ok := open_wait(t, &fresh)
	defer machine.destroy(&fresh)
	defer destroy(&w)
	if !fresh_ok {
		return
	}
	testing.expect(t, set_breakpoint(&w, 0x08))
	testing.expect_value(t, step_over(&w), Stop.Running)
	testing.expect(t, clear_breakpoint(&w, 0x08))
	machine.push_key(&fresh, machine.SCANCODE_RETURN, true)
	testing.expect_value(t, settle(&w, .Running), Stop.None)
	testing.expect_value(t, pc(&w), 0x08)
	testing.expect_value(t, fresh.breakpoints.count, 0)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
