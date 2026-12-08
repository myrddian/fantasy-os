/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// Kernel-level debugging tools (ADR 0011 "Debugging through MCP"). They read only the records of
// spec/abi/kernel-v2.md, found through the info block at 00001000 (or a v1 kernel's at 003FFF00),
// and decode them with machine.read_kernel_view. task_list and symbol_lookup are tool errors
// without a valid info block, and crash_report then shows the CPU alone.

KERNEL_TOOL_COUNT :: 3

kernel_tools :: proc() -> [KERNEL_TOOL_COUNT]Tool {
	lookup := object_schema()
	lookup.properties["name"] = {type = "string"}
	lookup.properties["address"] = {type = "integer", minimum = 0, maximum = 0xffffffff}
	no_args := object_schema()
	return {
		{"crash_report", "The CPU state and the kernel's last crash record, backtrace as name+offset.", no_args},
		{"task_list", "The live tasks of the kernel's task table, with states, priorities and heap pages.", no_args},
		{"symbol_lookup", "{name} gives a symbol's shim and target, {address} the name+offset it belongs to.", lookup},
	}
}

call_kernel_tool :: proc(system: ^machine.Machine, call: Reply, name: string, arguments: json.Object) -> bool {
	switch name {
	case "symbol_lookup":
		return symbol_lookup(system, call, arguments)
	case "crash_report", "task_list":
		if len(arguments) != 0 {
			return tool_error(call, "This tool accepts no arguments")
		}
		if name == "crash_report" {
			return crash_report(system, call)
		}
		return task_list(system, call)
	}
	return rpc_error(call, -32602, "Unknown tool")
}

kernel_error_message :: proc(error: machine.Kernel_Error) -> string {
	switch error {
	case .No_Kernel:
		return "No kernel is running: neither 00001000 nor 003FFF00 holds an info block with the magic C32K"
	case .Bad_Version:
		return "The kernel info block is not version 2 at 00001000 or version 1 at 003FFF00"
	case .Bad_Layout:
		return "The kernel info block gives a record that is misaligned or leaves RAM, a task capacity other " +
			"than 64 or a memory map that does not fit RAM"
	case .Truncated_Symbols:
		return "The kernel symbol table is truncated: its count exceeds its capacity or it runs past RAM"
	case .Corrupt_Record:
		return "The kernel's current task id, a task entry or the crash record holds a field outside its range"
	case .None:
	}
	return ""
}

// "name+offset" for an address of the crash record, resolved as it was at the crash, or "" when
// it cannot be placed. The offset is decimal, as the shell's sym prints it.
crash_symbol :: proc(view: machine.Kernel_View, address: u32) -> string {
	place, found := machine.resolve_crash_address(view, address)
	return fmt.tprintf("%s+%d", place.name, place.offset) if found else ""
}

Cpu_Summary :: struct {
	phase:                  cpu.Phase,
	fault:                  cpu.Fault,
	clocks:                 u64,
	pc, npc, fault_address: u32,
}

Frame_Symbol :: struct {
	address: u32,
	symbol:  string,
}

Crash_Summary :: struct {
	sequence, task:                       u32,
	name:                                 string,
	reason, pc:                           u32,
	pc_symbol:                            string,
	npc, fault_address, dsp, rsp, fp:     u32,
	ds_limit, ds_base, rs_limit, rs_base: u32,
	ie:                                   u32,
	backtrace:                            []Frame_Symbol,
	record_version:                       Maybe(u32) `json:"record_version,omitempty"`,
	refusal_cause:                        Maybe(u32) `json:"refusal_cause,omitempty"`,
	refusal_name:                         Maybe(string) `json:"refusal_name,omitempty"`,
}

// stopped is true when the CPU halted or faulted. delivery_in_progress means the trap frame's
// STATUS is 1: inside the kernel's handler, or, with stopped, a halt during delivery such as a
// double fault or a bus error on the spill. trap is then the frame, which holds the first trap.
Crash_Reply :: struct {
	cpu:                  Cpu_Summary,
	stopped:              bool,
	delivery_in_progress: bool,
	trap:                 Maybe(machine.Trap_Frame) `json:"trap,omitempty"`,
	kernel:               bool,
	kernel_error:         Maybe(string) `json:"kernel_error,omitempty"`,
	crash:                Maybe(Crash_Summary) `json:"crash,omitempty"`,
}

crash_report :: proc(system: ^machine.Machine, call: Reply) -> bool {
	report := machine.read_crash_report(system)
	state := report.state
	result := Crash_Reply{
		cpu = {state.phase, state.fault, state.clocks, state.native.ir_address, state.native.npc,
			state.native.fault_address},
		stopped = state.phase == .Halted || state.phase == .Faulted,
		delivery_in_progress = report.in_delivery,
		kernel = report.kernel == .None,
	}
	if report.in_delivery {
		result.trap = report.frame
	}
	if report.kernel != .None {
		result.kernel_error = kernel_error_message(report.kernel)
		return large_result(call, result)
	}
	defer machine.destroy_kernel_view(&report.view)
	if record := report.view.crash; record.sequence != 0 {
		backtrace := make([]Frame_Symbol, len(record.backtrace))
		for address, index in record.backtrace {
			backtrace[index] = {address, crash_symbol(report.view, address)}
		}
		summary := Crash_Summary{
			record.sequence, record.task, record.name, record.reason, record.pc,
			crash_symbol(report.view, record.pc), record.npc, record.fault_address, record.dsp, record.rsp,
			record.fp, record.ds_limit, record.ds_base, record.rs_limit, record.rs_base, record.ie, backtrace,
			nil, nil, nil,
		}
		if record.version != 0 {
			summary.record_version = record.version
			summary.refusal_cause = record.refusal_cause
			if record.refusal_cause != 0 {
				summary.refusal_name = cpu.refusal_name(record.refusal_cause)
			}
		}
		result.crash = summary
	}
	return large_result(call, result)
}

@(rodata)
TASK_STATES := [?]string{"free", "ready", "running", "blocked", "sleeping", "held"}
@(rodata)
TASK_PRIORITIES := [?]string{"system", "interactive", "background"}

// The kernel view bounds every field, so 64 of these fit under the reply cap.
Task_Summary :: struct {
	id:              u32,
	state, priority: string,
	name:            string,
	pages, entry:    u32,
}

task_list :: proc(system: ^machine.Machine, call: Reply) -> bool {
	view, error := machine.read_kernel_view(system)
	if error != .None {
		return tool_error(call, kernel_error_message(error))
	}
	defer machine.destroy_kernel_view(&view)
	live := machine.live_tasks(view)
	tasks := make([]Task_Summary, len(live))
	for task, index in live {
		tasks[index] = {
			task.id, TASK_STATES[task.state], TASK_PRIORITIES[task.priority], task.name,
			task.heap_pages, task.entry,
		}
	}
	return large_result(call, struct {
		current, ticks: u32,
		tasks:          []Task_Summary,
	}{view.info.current_task, view.info.ticks, tasks})
}

Symbol_Entry :: struct {
	name:         string,
	shim, target: u32,
	withdrawn:    bool,
}

Symbol_Address :: struct {
	address:      u32,
	symbol:       string,
	name:         string,
	offset:       u32,
	kind:         machine.Symbol_Kind,
	shim, target: u32,
	task:         Maybe(u32) `json:"task,omitempty"`,
}

symbol_lookup :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	name, is_name := arguments["name"].(json.String)
	address, is_address := unsigned_argument(arguments["address"], 0, 0xffffffff)
	if len(arguments) != 1 || !(is_name && name != "") && !is_address {
		return tool_error(call, "Give either a non-empty name or an address from 0 to FFFFFFFF")
	}
	view, error := machine.read_kernel_view(system)
	if error != .None {
		return tool_error(call, kernel_error_message(error))
	}
	defer machine.destroy_kernel_view(&view)

	if is_name {
		symbol, found := machine.find_symbol(view, name)
		if !found {
			return tool_error(call, fmt.tprintf("No symbol '%s'", name))
		}
		return tool_result(call, Symbol_Entry{symbol.name, symbol.shim, symbol.target, symbol.target == 0})
	}
	place, found := machine.resolve_address(view, address)
	if !found {
		return tool_error(call, fmt.tprintf("No symbol at %08x", address))
	}
	result := Symbol_Address{
		address, fmt.tprintf("%s+%d", place.name, place.offset), place.name, place.offset, place.kind,
		place.shim, place.target, nil,
	}
	if place.kind == .Program {
		result.task = place.task
	}
	return tool_result(call, result)
}

// tool_result for a result that may not fit twice under the reply cap. As console_read does, the
// text copy is replaced by a short note when the whole reply would be too large.
large_result :: proc(call: Reply, result: $T) -> bool {
	Result :: struct {
		content:           [1]Text_Content,
		structuredContent: T,
		isError:           bool,
	}
	data, error := json.marshal(result, JSON_OPTIONS)
	if error != nil {
		return false
	}
	full := Result{{{"text", string(data)}}, result, false}
	whole, whole_error := json.marshal(struct {
		jsonrpc: string,
		id:      json.Value,
		result:  Result,
	}{"2.0", call.id, full}, JSON_OPTIONS)
	if whole_error != nil {
		return false
	}
	if len(whole) + 1 > MAX_RESPONSE_BYTES {
		full.content[0].text = "The result is in structuredContent"
	}
	return reply(call, full)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
