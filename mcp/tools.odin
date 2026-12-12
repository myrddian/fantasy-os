/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import "core:strconv"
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
	minimum: Maybe(u32) `json:"minimum,omitempty"`,
	maximum: Maybe(u32) `json:"maximum,omitempty"`,
}

TOOL_COUNT :: 12 + DEBUG_TOOL_COUNT + SOUND_TOOL_COUNT + KERNEL_TOOL_COUNT +
	PROFILE_TOOL_COUNT + GLYPH_TOOL_COUNT + FS_TOOL_COUNT + FS_METADATA_TOOL_COUNT + DISK_TOOL_COUNT + 1 +
	WORKBENCH_TOOL_COUNT + CONSOLE_TOOL_COUNT + FRAME_TOOL_COUNT + GFX_TIMELINE_TOOL_COUNT
TOOL_PAGE_SIZE :: 30

list_tools :: proc(call: Reply, desktop: bool, cursor: string) -> bool {
	empty := object_schema()
	clocks := object_schema("clocks")
	clocks.properties["clocks"] = {type = "integer", minimum = 1, maximum = machine.MAX_CLOCKS}
	word := object_schema("word")
	word.properties["word"] = {type = "integer", minimum = 0, maximum = 0xffffffff}
	scratch := object_schema("bank", "start", "count")
	bank_names := [2]string{"A", "M"}
	scratch.properties["bank"] = {type = "string", enum_values = bank_names[:]}
	scratch.properties["start"] = {type = "integer", minimum = 0, maximum = 255}
	scratch.properties["count"] = {type = "integer", minimum = 1, maximum = 64}
	text := object_schema("text")
	text.properties["text"] = {type = "string"}
	base := [?]Tool{
		{"machine_reset", "Reset CPU and volatile devices to boot.", empty},
		{"cpu_inspect", "Read CPU, scratchpad and native stack state.", empty},
		{"run_clocks", "Run up to the clock budget, halt or fault.", clocks},
		{"step_microinstruction", "Run one microinstruction, including waits.", empty},
		{"input_push", "Queue a guest input event word.", word},
		{"mailbox_send", "Send one word to the guest mailbox.", word},
		{"mailbox_receive", "Take one word from the guest mailbox.", empty},
		{"scratch_read", "Read words from scratchpad A or M.", scratch},
		{"console_type", "Queue text as Unicode input events.", text},
		{"console_read", "Read the text screen and cursor.", empty},
		{"sequencer_state", "Read all four sequencer channels.", empty},
		{"video_inspect", "Inspect scene, Copper, raster and Blitter state.", empty},
	}
	tools: [TOOL_COUNT]Tool
	at := copy(tools[:], base[:])
	extra := debug_tools()
	at += copy(tools[at:], extra[:])
	sound := sound_tools(empty)
	at += copy(tools[at:], sound[:])
	kernel := kernel_tools()
	at += copy(tools[at:], kernel[:])
	profile := profile_tools(empty)
	at += copy(tools[at:], profile[:])
	glyph := glyph_tools()
	at += copy(tools[at:], glyph[:])
	fs := fs_tools()
	at += copy(tools[at:], fs[:])
	metadata := fs_metadata_tools()
	at += copy(tools[at:], metadata[:])
	disk := disk_tools(empty)
	at += copy(tools[at:], disk[:])
	tools[at] = guest_run_tool()
	at += 1
	workbench := workbench_tools()
	at += copy(tools[at:], workbench[:])
	consoles := console_tools()
	at += copy(tools[at:], consoles[:])
	frame := frame_tools()
	at += copy(tools[at:], frame[:])
	timeline := gfx_timeline_tools()
	copy(tools[at:], timeline[:])
	if desktop {
		return list_desktop_tools(call, tools[:], empty, cursor)
	}
	return tools_page(call, tools[:], cursor)
}

@(private)
tools_page :: proc(call: Reply, tools: []Tool, cursor: string) -> bool {
	start := 0
	if cursor != "" {
		parsed, ok := strconv.parse_int(cursor, 10)
		if !ok || parsed <= 0 || parsed >= len(tools) || parsed % TOOL_PAGE_SIZE != 0 {
			return rpc_error(call, -32602, "Invalid tool list cursor")
		}
		start = parsed
	}
	end := min(start + TOOL_PAGE_SIZE, len(tools))
	next := fmt.tprintf("%d", end) if end < len(tools) else ""
	return reply(call, struct {
		tools: []Tool,
		nextCursor: string `json:"nextCursor,omitempty"`,
	}{tools[start:end], next})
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
		return call_desktop_tool(server.view, server.fs_pending, call, name, arguments)
	}

	system := server.system
	if fs_tool(name) {
		return call_fs_tool(system, nil, false, call, name, arguments)
	}
	if disk_tool(name) {
		return call_disk_tool(system, call, name, arguments)
	}
	if name == GUEST_RUN_TOOL {
		return call_guest_run(system, nil, false, call, arguments)
	}
	if workbench_tool(name) {
		return call_workbench(system, nil, false, call, name, arguments)
	}
	if gfx_timeline_tool(name) {
		return call_gfx_timeline(system, call, name, arguments)
	}
	if handled, known := call_console_tool(system, call, name, arguments); known {
		return handled
	}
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
