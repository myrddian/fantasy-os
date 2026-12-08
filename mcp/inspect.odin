/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import hw "cons32:simulator/bindings"
import "cons32:simulator/machine"

// The cpu_inspect reply: the machine state plus the trap registers of native ISA v3. A18 holds
// the trap frame address and A19 the handler. The frame is decoded while a trap is delivered
// (A18 not zero and STATUS 1), and omitted otherwise.
Inspection :: struct {
	using _: machine.State,
	trap_frame: u32,
	trap_handler: u32,
	trap: Maybe(machine.Trap_Frame) `json:"trap,omitempty"`,
	refusal_names: Maybe(Refusal_Names) `json:"refusal_names,omitempty"`,
}

Refusal_Names :: struct {
	first, reply, exception: string,
}

// Also the reply of machine_reset, so a reset and a fresh machine inspect alike.
cpu_inspect :: proc(system: ^machine.Machine, call: Reply) -> bool {
	state := machine.inspect(system)
	registers: [2]u32
	machine.read_scratch(system, .A, 18, 2, registers[:])
	result := Inspection{state, registers[0], registers[1], nil, nil}
	if state.native.bus_profile == hw.BUS_PROFILE_V5_1 {
		result.refusal_names = Refusal_Names{
			hw.refusal_name(state.native.fault_kind),
			hw.refusal_name(state.native.fault_reply),
			hw.refusal_name(state.native.fault_cause),
		}
	}
	if frame, ok := machine.read_trap_frame(system); ok {
		result.trap = frame
	}
	return tool_result(call, result)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
