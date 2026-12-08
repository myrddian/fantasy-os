/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "cons32:simulator/machine"

PROFILE_TOOL_COUNT :: 3
// Both JSON forms of a reply and its escaped request ID need to fit the response cap.
PROFILE_PAGE_ROWS :: 20

@(rodata)
PROFILE_MODES := [?]string{"sampled", "exact"}

profile_tools :: proc(empty: Schema) -> [PROFILE_TOOL_COUNT]Tool {
	start := object_schema()
	start.properties["mode"] = {type = "string", enum_values = PROFILE_MODES[:]}
	start.properties["period"] = {type = "integer", minimum = 1, maximum = machine.PROFILE_MAX_PERIOD}
	page := object_schema()
	page.properties["from_opcode"] = {type = "integer", minimum = 0, maximum = machine.PROFILE_OPCODE_COUNT - 1}
	page.properties["from"] = {type = "integer", minimum = 0}
	return {
		{"profile_start", "Start a sampled (default) or exact native profile.", start},
		{"profile_read", "Read native profile counters.", page},
		{"profile_stop", "Stop and read the native profile.", page},
	}
}

call_profile_tool :: proc(system: ^machine.Machine, call: Reply, name: string, arguments: json.Object) -> bool {
	if name == "profile_start" {
		return profile_start(system, call, arguments)
	}
	mode, present := machine.profile_mode(system)
	if !present {
		return tool_error(call, "No native profile has started")
	}
	if mode == .Sampled {
		from, valid := page_cursor(arguments, "from", max(u32))
		if !valid {
			return tool_error(call, "A sampled profile reads with from, an integer of at least 0")
		}
		if name == "profile_stop" {
			machine.profile_stop(system)
		}
		return read_samples(system, call, from)
	}
	from_opcode, valid := page_cursor(arguments, "from_opcode", machine.PROFILE_OPCODE_COUNT - 1)
	if !valid {
		return tool_error(call, "from_opcode must be an integer from 0 to 255")
	}
	if name == "profile_stop" {
		machine.profile_stop(system)
	}
	rows: [PROFILE_PAGE_ROWS]machine.Profile_Row
	report, _ := machine.profile_read(system, from_opcode, rows[:])
	return tool_result(call, report)
}

// The optional cursor of a read or stop, the only argument it accepts. It defaults to zero.
@(private = "file")
page_cursor :: proc(arguments: json.Object, key: string, maximum: u32) -> (u32, bool) {
	if len(arguments) == 0 {
		return 0, true
	}
	cursor, present := arguments[key]
	value, valid := unsigned_argument(cursor, 0, maximum)
	return value, len(arguments) == 1 && present && valid
}

@(private = "file")
profile_start :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	options: machine.Profile_Options
	known := 0
	if value, present := arguments["mode"]; present {
		known += 1
		text, _ := value.(json.String)
		switch text {
		case "sampled":
		case "exact":
			options.mode = .Exact
		case:
			return tool_error(call, "mode must be sampled or exact")
		}
	}
	if value, present := arguments["period"]; present {
		known += 1
		valid: bool
		options.period, valid = unsigned_argument(value, 1, machine.PROFILE_MAX_PERIOD)
		if !valid || options.mode == .Exact {
			return tool_error(call, "period must be an integer from 1 to 1000000, for a sampled profile")
		}
	}
	if known != len(arguments) {
		return tool_error(call, "profile_start accepts only mode and period")
	}
	if !machine.profile_start(system, options) {
		return tool_error(call, "A native profile is already running")
	}
	return call_profile_tool(system, call, "profile_read", {})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
