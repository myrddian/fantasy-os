package mcp

import "core:encoding/json"
import "cons32:simulator/machine"

PROFILE_TOOL_COUNT :: 3
// Both JSON forms of a reply and its escaped request ID need to fit the response cap.
PROFILE_PAGE_ROWS :: 20

profile_tools :: proc(empty: Schema) -> [PROFILE_TOOL_COUNT]Tool {
	page := object_schema()
	page.properties["from_opcode"] = {type = "integer", minimum = 0, maximum = machine.PROFILE_OPCODE_COUNT - 1}
	return {
		{"profile_start", "Start counting native dispatches and the clocks between them.", empty},
		{"profile_read", "Read a page of native profile counters without advancing the CPU.", page},
		{"profile_stop", "Freeze the native profile and return a page of its counters.", page},
	}
}

call_profile_tool :: proc(system: ^machine.Machine, call: Reply, name: string, arguments: json.Object) -> bool {
	from_opcode: u32
	if name == "profile_start" {
		if len(arguments) != 0 {
			return tool_error(call, "This tool accepts no arguments")
		}
		if !machine.profile_start(system) {
			return tool_error(call, "A native profile is already running")
		}
	} else {
		cursor, present := arguments["from_opcode"]
		if len(arguments) != 0 {
			valid: bool
			from_opcode, valid = unsigned_argument(cursor, 0, machine.PROFILE_OPCODE_COUNT - 1)
			if len(arguments) != 1 || !present || !valid {
				return tool_error(call, "from_opcode must be an integer from 0 to 255")
			}
		}
		if name == "profile_stop" && !machine.profile_stop(system) {
			return tool_error(call, "No native profile has started")
		}
	}
	rows: [PROFILE_PAGE_ROWS]machine.Profile_Row
	report, ok := machine.profile_read(system, from_opcode, rows[:])
	if !ok {
		return tool_error(call, "No native profile has started")
	}
	return tool_result(call, report)
}
