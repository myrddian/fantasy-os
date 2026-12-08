/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// Machine-level debugging tools (ADR 0011 "Debugging through MCP"). Memory access is RAM only,
// 00000000 to RAM_SIZE - 1: a read of the device range has side effects, such as popping a FIFO.

DEBUG_TOOL_COUNT :: 7
// The schema admits the last address of the largest RAM. A call checks the machine's own size.
RAM_LAST :: cpu.RAM_MAX_BYTES - 1

// Package-level so the schema slice outlives debug_tools.
@(rodata)
STACK_KINDS := [?]string{"data", "frames", "calls"}

debug_tools :: proc() -> [DEBUG_TOOL_COUNT]Tool {
	width := Property{type = "integer", minimum = 1, maximum = 4}
	address := Property{type = "integer", minimum = 0, maximum = RAM_LAST}
	any_address := Property{type = "integer", minimum = 0, maximum = 0xffffffff}

	read := object_schema("address", "count")
	read.properties["address"] = address
	read.properties["count"] = {type = "integer", minimum = 1, maximum = machine.MAX_ACCESS_COUNT}
	read.properties["width"] = width

	write := object_schema("address", "values")
	write.properties["address"] = address
	write.properties["values"] = {
		type = "array",
		items = Item{"integer", 0, 0xffffffff},
		min_items = 1,
		max_items = machine.MAX_ACCESS_COUNT,
	}
	write.properties["width"] = width

	point := object_schema("address")
	point.properties["address"] = any_address

	run := object_schema("clocks")
	run.properties["clocks"] = {type = "integer", minimum = 1, maximum = machine.MAX_RUN_CLOCKS}

	stack := object_schema("kind")
	stack.properties["kind"] = {type = "string", enum_values = STACK_KINDS[:]}
	stack.properties["max"] = {type = "integer", minimum = 1, maximum = machine.MAX_STACK_ENTRIES}

	no_args := object_schema()
	return {
		{"memory_read", "Read RAM bytes (width 1) or words (width 4 by default).", read},
		{"memory_write", "Write bytes or words to guest RAM.", write},
		{"step_native", "Step to the next native opcode, halt or fault.", no_args},
		{"breakpoint_set", "Set a breakpoint at an opcode byte address.", point},
		{"breakpoint_clear", "Clear a breakpoint by address.", point},
		{"run_until", "Run to a breakpoint, halt, fault or the clock budget.", run},
		{"stack_read", "Read data stack entries or call frames, top first.", stack},
	}
}

object_schema :: proc(required: ..string) -> Schema {
	schema := Schema{type = "object", properties = make(map[string]Property)}
	if len(required) > 0 {
		// The variadic slice dies with this call, so the schema keeps its own copy.
		schema.required = make([]string, len(required))
		copy(schema.required, required)
	}
	return schema
}

call_debug_tool :: proc(system: ^machine.Machine, call: Reply, name: string, arguments: json.Object) -> bool {
	switch name {
	case "memory_read":
		return memory_read(system, call, arguments)
	case "memory_write":
		return memory_write(system, call, arguments)
	case "breakpoint_set", "breakpoint_clear":
		return breakpoint(system, call, name == "breakpoint_set", arguments)
	case "run_until":
		return run_until(system, call, arguments)
	case "stack_read":
		return stack_read(system, call, arguments)
	case "step_native":
		if len(arguments) != 0 {
			return tool_error(call, "This tool accepts no arguments")
		}
		return run_result(call, machine.step_native(system))
	}
	return call_kernel_tool(system, call, name, arguments)
}

// The optional width argument: 1 or 4, default 4. Reports whether it was valid.
width_argument :: proc(arguments: json.Object) -> (width: int, extra: int, valid: bool) {
	value, present := arguments["width"]
	if !present {
		return 4, 0, true
	}
	number, ok := unsigned_argument(value, 1, 4)
	return int(number), 1, ok && (number == 1 || number == 4)
}

debug_error_message :: proc(system: ^machine.Machine, error: machine.Debug_Error) -> string {
	switch error {
	case .Bad_Width:
		return "width must be 1 or 4"
	case .Bad_Count:
		return fmt.tprintf("count must be 1 to %d", machine.MAX_ACCESS_COUNT)
	case .Misaligned:
		return "A word access needs a 4-byte aligned address"
	case .Out_Of_Range:
		return fmt.tprintf("The access leaves RAM, which is 00000000 to %08X", system.ram_bytes - 1)
	case .Sequencer_Overlap:
		return "The write overlaps an active sequencer list, descriptor or data range"
	case .None:
	}
	return ""
}

memory_read :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	address, address_valid := unsigned_argument(arguments["address"], 0, system.ram_bytes - 1)
	count, count_valid := unsigned_argument(arguments["count"], 1, machine.MAX_ACCESS_COUNT)
	width, extra, width_valid := width_argument(arguments)
	if len(arguments) != 2 + extra || !address_valid || !count_valid || !width_valid {
		message := fmt.tprintf("address is 0 to %08X, count 1 to 256 and width 1 or 4", system.ram_bytes - 1)
		return tool_error(call, message)
	}
	values, error := machine.read_memory(system, address, int(count), width)
	if error != .None {
		return tool_error(call, debug_error_message(system, error))
	}
	return tool_result(call, struct { address: u32, width: int, values: []u32 }{address, width, values})
}

memory_write :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	address, address_valid := unsigned_argument(arguments["address"], 0, system.ram_bytes - 1)
	list, is_list := arguments["values"].(json.Array)
	width, extra, width_valid := width_argument(arguments)
	if len(arguments) != 2 + extra || !address_valid || !is_list || !width_valid {
		message := fmt.tprintf("address is 0 to %08X, values an array and width 1 or 4", system.ram_bytes - 1)
		return tool_error(call, message)
	}
	limit := u32(0xff) if width == 1 else 0xffffffff
	values := make([]u32, len(list))
	for entry, index in list {
		value, valid := unsigned_argument(entry, 0, limit)
		if !valid {
			return tool_error(call, fmt.tprintf("Every value must be an integer from 0 to %d", limit))
		}
		values[index] = value
	}
	if error := machine.write_memory(system, address, values, width); error != .None {
		return tool_error(call, debug_error_message(system, error))
	}
	return tool_result(call, struct { written: int }{len(values)})
}

breakpoint :: proc(
	system: ^machine.Machine,
	call: Reply,
	set: bool,
	arguments: json.Object,
	view: ^debugview.Debug_View = nil,
) -> bool {
	address, valid := unsigned_argument(arguments["address"], 0, 0xffffffff)
	if len(arguments) != 1 || !valid {
		return tool_error(call, "address must be a 32-bit unsigned integer")
	}
	ok: bool
	if view != nil {
		ok = debugview.set_breakpoint(view, address) if set else debugview.clear_breakpoint(view, address)
	} else {
		ok = machine.set_breakpoint(system, address) if set else machine.clear_breakpoint(system, address)
	}
	if set && !ok {
		return tool_error(call, fmt.tprintf("The byte address must be even and at most %d breakpoints may be set",
			machine.MAX_BREAKPOINTS))
	}
	if !ok {
		return tool_error(call, "No breakpoint is set at that address")
	}
	points: [machine.MAX_BREAKPOINTS]u32
	count := 0
	for point in system.breakpoints.addresses[:system.breakpoints.count] {
		if view == nil || debugview.has_breakpoint(view, point) {
			points[count] = point
			count += 1
		}
	}
	return tool_result(call, struct { breakpoints: []u32 }{points[:count]})
}

run_until :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	clocks, valid := unsigned_argument(arguments["clocks"], 1, machine.MAX_RUN_CLOCKS)
	if len(arguments) != 1 || !valid {
		return tool_error(call, fmt.tprintf("clocks must be an integer from 1 to %d", machine.MAX_RUN_CLOCKS))
	}
	run, reason := machine.run_until(system, clocks)
	return tool_result(call, struct {
		stop: machine.Stop_Reason,
		clocks, retired: u64,
		state: machine.State,
	}{reason, run.clocks, run.retired, run.state}, run.state.fault != .None)
}

stack_read :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	kind, is_string := arguments["kind"].(json.String)
	limit, limit_valid := unsigned_argument(arguments["max"], 1, machine.MAX_STACK_ENTRIES)
	_, has_limit := arguments["max"]
	if !has_limit {
		limit, limit_valid = machine.MAX_FRAMES, true
	}
	if len(arguments) != 1 + int(has_limit) || !is_string ||
	   (kind != "data" && kind != "frames" && kind != "calls") || !limit_valid {
		return tool_error(call, "kind must be data, frames or calls and max 1 to 256")
	}
	if kind == "data" {
		values := machine.read_data_stack(system, int(limit))
		return tool_result(call, struct { values: []u32 }{values})
	}
	// frames follows FP alone; calls scans the return stack, so it also lists the callers of
	// functions without a frame (ADR 0034), with fp 0.
	chain := machine.call_chain(system, int(limit)) if kind == "calls" else machine.frame_chain(system, int(limit))
	return tool_result(call, struct { frames: []machine.Call_Frame }{chain})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
