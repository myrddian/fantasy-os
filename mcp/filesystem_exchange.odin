package mcp

import "base:runtime"
import "core:encoding/json"
import "core:time"
import "cons32:simulator/machine"

Pending_FS :: struct {
	system: ^machine.Machine,
	address: u32,
	operation: machine.Workspace_Operation,
	offset, count: u32,
	call: Reply,
	id: [MAX_ID_BYTES]byte,
}

@(private)
fs_address :: proc(system: ^machine.Machine, attached: bool) -> (u32, string) {
	start := time.tick_now()
	for clocks := 0; clocks < FS_BOOT_BUDGET && time.tick_since(start) < 2 * time.Second;
	    clocks += FS_CLOCK_CHUNK {
		if address := machine.workspace_address(system); address != 0 {
			state := machine.workspace_state(system, address)
			switch state {
			case .Idle, .Done:
				return address, ""
			case .Requested, .Running:
				return 0, "A previous guest filesystem request is still active"
			}
			return 0, "The guest returned an invalid workspace state"
		}
		if attached || !fs_advance(system) {
			break
		}
	}
	return 0, "The guest workspace is unavailable. Boot a supported kernel and mounted system disk"
}

@(private)
fs_submit :: proc(
	system: ^machine.Machine,
	pending: ^Pending_FS,
	call: Reply,
	address: u32,
	request: machine.Workspace_Request,
) -> bool {
	machine.workspace_request(system, address, request)
	if pending != nil {
		pending^ = {system, address, request.operation, request.offset, request.count, call, {}}
		if id, is_string := call.id.(json.String); is_string {
			length := copy(pending.id[:], id)
			pending.call.id = json.String(string(pending.id[:length]))
		}
		return true
	}
	start := time.tick_now()
	for clocks := 0; clocks < FS_BUDGET && time.tick_since(start) < 1500 * time.Millisecond;
	    clocks += FS_CLOCK_CHUNK {
		running := fs_advance(system)
		if machine.workspace_state(system, address) == .Done {
			return fs_complete(system, call, address, request.operation, request.offset, request.count)
		}
		if !running {
			break
		}
	}
	return fs_interrupted(system, address, call)
}

@(private)
fs_advance :: proc(system: ^machine.Machine) -> bool {
	_, stop := machine.run_until(system, FS_CLOCK_CHUNK)
	return stop == .Budget
}

fs_poll :: proc(pending: ^Pending_FS, stopped: bool) -> bool {
	runtime.DEFAULT_TEMP_ALLOCATOR_TEMP_GUARD()
	context.allocator = context.temp_allocator
	if machine.workspace_state(pending.system, pending.address) == .Done {
		return fs_complete(pending.system, pending.call, pending.address, pending.operation,
			pending.offset, pending.count)
	}
	if stopped {
		return fs_interrupted(pending.system, pending.address, pending.call)
	}
	return true
}

@(private)
fs_interrupted :: proc(system: ^machine.Machine, address: u32, call: Reply) -> bool {
	if machine.workspace_state(system, address) == .Requested {
		return tool_error(call, "The guest filesystem request is queued and may still run after execution resumes")
	}
	return tool_error(call, "The guest stopped before replying. The filesystem request may finish after execution resumes")
}

@(private)
fs_complete :: proc(
	system: ^machine.Machine,
	call: Reply,
	address: u32,
	operation: machine.Workspace_Operation,
	offset, count: u32,
) -> bool {
	result, valid := machine.workspace_reply(system, address)
	if !valid {
		return tool_error(call, "The guest returned an invalid workspace reply")
	}
	if error := fs_guest_error(result.result); error != "" {
		return tool_error(call, error)
	}
	switch operation {
	case .List:
		return fs_list_result(call, result)
	case .Read:
		return fs_read_result(call, offset, result)
	case .Write:
		checkpoint := machine.checkpoint_disk(system)
		return tool_result(call, struct {
			version, size: u32,
			checkpoint: machine.Disk_Checkpoint,
		}{result.version, count, checkpoint}, checkpoint == .Busy || checkpoint == .Failed)
	}
	return false
}
