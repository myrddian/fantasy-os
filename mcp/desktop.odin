/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

@(private)
desktop_shared_tool :: proc(name: string) -> bool {
	if fs_tool(name) || disk_tool(name) || name == GUEST_RUN_TOOL || workbench_tool(name) {
		return true
	}
	switch name {
	case "console_read", "console_type", "cpu_inspect", "video_inspect", "sequencer_state", "glyph_read",
	     "gfx_timeline", "gfx_timeline_detail",
	     "task_list", "symbol_lookup", "crash_report", "breakpoint_set", "breakpoint_clear", "memory_read", "stack_read",
	     "profile_start", "profile_read", "profile_stop":
		return true
	}
	return false
}

list_desktop_tools :: proc(call: Reply, shared: []Tool, empty: Schema, cursor: string) -> bool {
	tools: [TOOL_COUNT + 4]Tool
	count := 0
	for tool in shared {
		if desktop_shared_tool(tool.name) && !gfx_timeline_tool(tool.name) {
			tools[count] = tool
			count += 1
		}
	}
	controls := [?]Tool{
		{"machine_status", "Read the live desktop's execution state and clock without advancing it.", empty},
		{"machine_pause", "Pause the live desktop at the next native dispatch edge.", empty},
		{"machine_resume", "Continue the live desktop at its normal frame rate.", empty},
		{"step_native", "Advance to the next native dispatch edge and leave the desktop paused.", empty},
	}
	count += copy(tools[count:], controls[:])
	// Listed last so the first page stays within the 8 KiB reply the workspace test bounds.
	for tool in shared {
		if gfx_timeline_tool(tool.name) {
			tools[count] = tool
			count += 1
		}
	}
	return tools_page(call, tools[:count], cursor)
}

call_desktop_tool :: proc(
	view: ^debugview.Debug_View,
	pending: ^Pending_FS,
	call: Reply,
	name: string,
	arguments: json.Object,
) -> bool {
	system := view.machine
	if fs_tool(name) {
		return call_fs_tool(system, pending, view.paused, call, name, arguments)
	}
	if disk_tool(name) {
		return call_disk_tool(system, call, name, arguments)
	}
	if name == GUEST_RUN_TOOL {
		return call_guest_run(system, pending, view.paused, call, arguments)
	}
	if workbench_tool(name) {
		return call_workbench(system, pending, view.paused, call, name, arguments)
	}
	if gfx_timeline_tool(name) {
		return call_gfx_timeline(system, call, name, arguments)
	}
	switch name {
	case "machine_status", "machine_pause", "machine_resume", "step_native":
		return desktop_control(view, call, name, arguments)
	case "console_type":
		return console_type(system, call, arguments)
	case "sequencer_state":
		return sequencer_state(system, call, arguments)
	case "video_inspect":
		return video_inspect(system, call, arguments)
	case "glyph_read":
		return glyph_read(system, call, arguments)
	case "profile_start", "profile_read", "profile_stop":
		return call_profile_tool(system, call, name, arguments)
	case "console_read", "cpu_inspect":
		if len(arguments) != 0 {
			return tool_error(call, "This tool accepts no arguments")
		}
		if name == "console_read" {
			return console_read(system, call)
		}
		return cpu_inspect(system, call)
	case "breakpoint_set", "breakpoint_clear":
		return breakpoint(system, call, name == "breakpoint_set", arguments, view)
	case:
		if desktop_shared_tool(name) {
			return call_debug_tool(system, call, name, arguments)
		}
		return tool_error(call, "This tool is unavailable on the live desktop")
	}
}

@(private)
desktop_control :: proc(
	view: ^debugview.Debug_View,
	call: Reply,
	name: string,
	arguments: json.Object,
) -> bool {
	if len(arguments) != 0 {
		return tool_error(call, "This tool accepts no arguments")
	}
	stop := debugview.Stop.None
	switch name {
	case "machine_pause":
		debugview.pause(view)
	case "machine_resume":
		state := machine.inspect(view.machine)
		if state.phase == .Halted || state.fault != .None {
			return tool_error(call, "The desktop has halted or faulted and cannot resume")
		}
		debugview.resume(view)
	case "step_native":
		stop = debugview.step(view, 1)
	}
	state := machine.inspect(view.machine)
	return tool_result(call, struct {
		paused: bool,
		clocks: u64,
		pc:     u32,
		phase:  cpu.Phase,
		stop:   debugview.Stop,
	}{view.paused, state.clocks, state.native.ir_address, state.phase, stop})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
