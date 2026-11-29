package mcp

import "core:encoding/json"
import "core:fmt"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

Tool :: struct {
	name: string,
	description: string,
	inputSchema: Schema,
}

Schema :: struct {
	type: string,
	properties: map[string]Property,
	required: []string `json:"required,omitempty"`,
	additionalProperties: bool,
}

Property :: struct {
	type: string,
	minimum: Maybe(u32) `json:"minimum,omitempty"`,
	maximum: Maybe(u32) `json:"maximum,omitempty"`,
	enum_values: []string `json:"enum,omitempty"`,
	items: Maybe(Item) `json:"items,omitempty"`,
	min_items: Maybe(u32) `json:"minItems,omitempty"`,
	max_items: Maybe(u32) `json:"maxItems,omitempty"`,
}

// The element schema of an array property.
Item :: struct {
	type: string,
	minimum: u32,
	maximum: u32,
}

TOOL_COUNT :: 12 + DEBUG_TOOL_COUNT + SOUND_TOOL_COUNT + KERNEL_TOOL_COUNT + PROFILE_TOOL_COUNT + GLYPH_TOOL_COUNT

list_tools :: proc(call: Reply, desktop: bool) -> bool {
	empty := Schema{type = "object", properties = make(map[string]Property)}
	clocks := Schema{
		type = "object",
		properties = make(map[string]Property),
		required = {"clocks"},
	}
	clocks.properties["clocks"] = {type = "integer", minimum = 1, maximum = machine.MAX_CLOCKS}
	word := Schema{
		type = "object",
		properties = make(map[string]Property),
		required = {"word"},
	}
	word.properties["word"] = {type = "integer", minimum = 0, maximum = 0xffffffff}
	scratch := Schema{
		type = "object",
		properties = make(map[string]Property),
		required = {"bank", "start", "count"},
	}
	scratch.properties["bank"] = {type = "string", enum_values = {"A", "M"}}
	scratch.properties["start"] = {type = "integer", minimum = 0, maximum = 255}
	scratch.properties["count"] = {type = "integer", minimum = 1, maximum = 64}
	text := Schema{
		type = "object",
		properties = make(map[string]Property),
		required = {"text"},
	}
	text.properties["text"] = {type = "string"}
	base := [?]Tool{
		{"machine_reset", "Restore the boot microprogram and reset the CPU and volatile devices.", empty},
		{"cpu_inspect", "Read CPU state, flags, 16 words of each scratchpad and native stack state.", empty},
		{"run_clocks", "Run up to the requested number of clock edges, stopping at halt or fault.", clocks},
		{"step_microinstruction", "Run through one microinstruction retirement, halt or fault, waits included.", empty},
		{"input_push", "Queue one guest input event word at the current edge.", word},
		{"mailbox_send", "Place one word in the guest's inbound mailbox.", word},
		{"mailbox_receive", "Consume one word from the guest's outbound mailbox.", empty},
		{"scratch_read", "Read 1 to 64 words of scratchpad A (256 words) or M (16 words).", scratch},
		{"console_type", "Queue text as Unicode character events. It fails if the input FIFO lacks room.", text},
		{"console_read", "Read the 80x30 text screen as 30 UTF-8 lines, trailing blanks trimmed, and the cursor.", empty},
		{"sequencer_state", "Read the four sequencer channels at the current machine boundary.", empty},
		{"video_inspect", "Inspect scene, Copper, raster page and Blitter state without advancing clocks.", empty},
	}
	tools: [TOOL_COUNT]Tool
	copy(tools[:len(base)], base[:])
	extra := debug_tools()
	copy(tools[len(base):], extra[:])
	sound := sound_tools(empty)
	copy(tools[len(base) + len(extra):], sound[:])
	kernel := kernel_tools()
	copy(tools[len(base) + len(extra) + len(sound):], kernel[:])
	profile := profile_tools(empty)
	glyph := glyph_tools()
	copy(tools[TOOL_COUNT - len(glyph) - len(profile):], profile[:])
	copy(tools[TOOL_COUNT - len(glyph):], glyph[:])
	if desktop {
		return list_desktop_tools(call, tools[:], empty)
	}
	return reply(call, struct { tools: [TOOL_COUNT]Tool }{tools})
}

call_tool :: proc(server: ^Server, call: Reply, params: json.Object) -> bool {
	name, has_name := params["name"].(json.String)
	if !has_name {
		return rpc_error(call, -32602, "A tool name is required")
	}

	value, has_args := params["arguments"]
	arguments, is_object := value.(json.Object)
	if has_args && !is_object {
		return rpc_error(call, -32602, "Tool arguments must be an object")
	}
	if server.view != nil {
		return call_desktop_tool(server.view, call, name, arguments)
	}

	system := server.system
	switch name {
	case "run_clocks":
		clocks, valid := clock_budget(arguments["clocks"])
		if len(arguments) != 1 || !valid {
			return tool_error(call, fmt.tprintf("clocks must be an integer from 1 to %d", machine.MAX_CLOCKS))
		}
		run, ok := machine.run_clocks(system, clocks)
		if !ok {
			return tool_error(call, "Clock budget rejected")
		}
		return run_result(call, run)
	case "scratch_read":
		return scratch_read(system, call, arguments)
	case "console_type":
		return console_type(system, call, arguments)
	case "sequencer_state":
		return sequencer_state(system, call, arguments)
	case "video_inspect":
		return video_inspect(system, call, arguments)
	case "glyph_read":
		return glyph_read(system, call, arguments)
	case "sound_inspect":
		return sound_inspect(system, call, arguments)
	case "sound_measure":
		return sound_measure(system, call, arguments)
	case "profile_start", "profile_read", "profile_stop":
		return call_profile_tool(system, call, name, arguments)
	case "input_push", "mailbox_send":
		word, valid := unsigned_argument(arguments["word"], 0, 0xffffffff)
		if len(arguments) != 1 || !valid {
			return tool_error(call, "word must be a 32-bit unsigned integer")
		}
		if name == "input_push" {
			if !machine.push_input(system, word) {
				return tool_error(call, "Input FIFO is full")
			}
		} else if !machine.send_mail(system, word) {
			return tool_error(call, "Inbound mailbox is full")
		}
		return tool_result(call, struct { accepted: bool }{true})
	case "machine_reset", "cpu_inspect", "step_microinstruction", "mailbox_receive", "console_read":
		if len(arguments) != 0 {
			return tool_error(call, "This tool accepts no arguments")
		}
		switch name {
		case "machine_reset":
			if !machine.reset(system) {
				return tool_error(call, "Boot image rejected")
			}
			return cpu_inspect(system, call)
		case "cpu_inspect":
			return cpu_inspect(system, call)
		case "step_microinstruction":
			return run_result(call, machine.step_microinstruction(system))
		case "console_read":
			return console_read(system, call)
		case "mailbox_receive":
			word, present := machine.receive_mail(system)
			return tool_result(call, struct { present: bool, word: u32 }{present, word})
		}
	}
	return call_debug_tool(system, call, name, arguments)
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

run_result :: proc(call: Reply, result: machine.Run_Result) -> bool {
	return tool_result(call, result, result.state.fault != .None)
}

tool_result :: proc(call: Reply, result: $T, is_error := false) -> bool {
	data, error := json.marshal(result, JSON_OPTIONS)
	if error != nil {
		return false
	}
	return reply(call, struct {
		content: [1]Text_Content,
		structuredContent: T,
		isError: bool,
	}{{{"text", string(data)}}, result, is_error})
}

tool_error :: proc(call: Reply, message: string) -> bool {
	return reply(call, struct {
		content: [1]Text_Content,
		isError: bool,
	}{{{"text", message}}, true})
}

Text_Content :: struct {
	type: string,
	text: string,
}

scratch_read :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	bank_name, is_string := arguments["bank"].(json.String)
	start, start_valid := unsigned_argument(arguments["start"], 0, 255)
	count, count_valid := unsigned_argument(arguments["count"], 1, 64)
	if len(arguments) != 3 || !is_string || (bank_name != "A" && bank_name != "M") ||
	   !start_valid || !count_valid {
		return tool_error(call, "bank must be A or M, start 0 to 255 and count 1 to 64")
	}
	bank := cpu.Bank.A if bank_name == "A" else cpu.Bank.M
	buffer: [64]u32
	words, ok := machine.read_scratch(system, bank, start, count, buffer[:])
	if !ok {
		return tool_error(call, "Range is outside the scratchpad bank (A has 256 words, M has 16)")
	}
	return tool_result(call, struct { words: []u32 }{words})
}
