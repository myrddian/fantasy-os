package mcp

import "core:encoding/json"
import "core:fmt"
import "cons32:simulator/machine"

Tool :: struct {
	name: string,
	description: string,
	inputSchema: Schema,
}

Schema :: struct {
	type: string,
	properties: map[string]Integer_Property,
	required: []string `json:"required,omitempty"`,
	additionalProperties: bool,
}

Integer_Property :: struct {
	type: string,
	minimum, maximum: u32,
}

list_tools :: proc(id: json.Value) -> bool {
	empty := Schema{type = "object", properties = make(map[string]Integer_Property)}
	clocks := Schema{
		type = "object",
		properties = make(map[string]Integer_Property),
		required = {"clocks"},
	}
	clocks.properties["clocks"] = {"integer", 1, machine.MAX_CLOCKS}
	word := Schema{
		type = "object",
		properties = make(map[string]Integer_Property),
		required = {"word"},
	}
	word.properties["word"] = {"integer", 0, 0xffffffff}
	tools := [7]Tool{
		{"machine_reset", "Restore the boot microprogram and reset the CPU and volatile devices.", empty},
		{"cpu_inspect", "Read CPU state, flags and both scratchpads at the current clock edge.", empty},
		{"run_clocks", "Run up to the requested number of clock edges, stopping at halt or fault.", clocks},
		{"step_microinstruction", "Run through one microinstruction retirement, halt or fault.", empty},
		{"input_push", "Queue one guest input event word at the current edge.", word},
		{"mailbox_send", "Place one word in the guest's inbound mailbox.", word},
		{"mailbox_receive", "Consume one word from the guest's outbound mailbox.", empty},
	}
	return reply(id, struct { tools: [7]Tool }{tools})
}

call_tool :: proc(server: ^Server, id: json.Value, params: json.Object) -> bool {
	name, has_name := params["name"].(json.String)
	if !has_name {
		return rpc_error(id, -32602, "A tool name is required")
	}

	value, has_args := params["arguments"]
	arguments, is_object := value.(json.Object)
	if has_args && !is_object {
		return rpc_error(id, -32602, "Tool arguments must be an object")
	}

	system := &server.system
	switch name {
	case "run_clocks":
		clocks, valid := clock_budget(arguments["clocks"])
		if len(arguments) != 1 || !valid {
			return tool_error(id, fmt.tprintf("clocks must be an integer from 1 to %d", machine.MAX_CLOCKS))
		}
		run, ok := machine.run_clocks(system, clocks)
		if !ok {
			return tool_error(id, "Clock budget rejected")
		}
		return run_result(id, run)
	case "input_push", "mailbox_send":
		word, valid := unsigned_argument(arguments["word"], 0, 0xffffffff)
		if len(arguments) != 1 || !valid {
			return tool_error(id, "word must be a 32-bit unsigned integer")
		}
		if name == "input_push" {
			if !machine.push_input(system, word) {
				return tool_error(id, "Input FIFO is full")
			}
		} else if !machine.send_mail(system, word) {
			return tool_error(id, "Inbound mailbox is full")
		}
		return tool_result(id, struct { accepted: bool }{true})
	case "machine_reset", "cpu_inspect", "step_microinstruction", "mailbox_receive":
		if len(arguments) != 0 {
			return tool_error(id, "This tool accepts no arguments")
		}
		switch name {
		case "machine_reset":
			if !machine.reset(system) {
				return tool_error(id, "Boot image rejected")
			}
			return tool_result(id, machine.inspect(system))
		case "cpu_inspect":
			return tool_result(id, machine.inspect(system))
		case "step_microinstruction":
			return run_result(id, machine.step_micro(system))
		case "mailbox_receive":
			word, present := machine.receive_mail(system)
			return tool_result(id, struct { present: bool, word: u32 }{present, word})
		}
	}
	return rpc_error(id, -32602, "Unknown tool")
}

clock_budget :: proc(value: json.Value) -> (u32, bool) {
	return unsigned_argument(value, 1, machine.MAX_CLOCKS)
}

unsigned_argument :: proc(value: json.Value, minimum, maximum: u32) -> (u32, bool) {
	#partial switch value in value {
	case json.Integer:
		if value >= i64(minimum) && value <= i64(maximum) {
			return u32(value), true
		}
	case json.Float:
		if value >= f64(minimum) && value <= f64(maximum) && f64(u32(value)) == value {
			return u32(value), true
		}
	}
	return 0, false
}

run_result :: proc(id: json.Value, result: machine.Run_Result) -> bool {
	return tool_result(id, result, result.state.fault != .None)
}

tool_result :: proc(id: json.Value, result: $T, is_error := false) -> bool {
	data, error := json.marshal(result, JSON_OPTIONS)
	if error != nil {
		return false
	}
	return reply(id, struct {
		content: [1]Text_Content,
		structuredContent: T,
		isError: bool,
	}{{{"text", string(data)}}, result, is_error})
}

tool_error :: proc(id: json.Value, message: string) -> bool {
	return reply(id, struct {
		content: [1]Text_Content,
		isError: bool,
	}{{{"text", message}}, true})
}

Text_Content :: struct {
	type: string,
	text: string,
}
