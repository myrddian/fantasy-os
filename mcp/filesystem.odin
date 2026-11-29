#+feature dynamic-literals
package mcp

import "core:bytes"
import "core:encoding/base64"
import "core:encoding/endian"
import "core:encoding/json"
import "core:fmt"
import "core:strings"
import "cons32:simulator/machine"

FS_TOOL_COUNT :: 3
FS_WRITE_CHUNK :: 8192
FS_BOOT_BUDGET :: 50_000_000
FS_BUDGET :: 40_000_000
FS_CLOCK_CHUNK :: 32_768

fs_tool :: proc(name: string) -> bool {
	return name == "fs.list" || name == "fs.read" || name == "fs.write"
}

fs_tools :: proc() -> [FS_TOOL_COUNT]Tool {
	path := Property{type = "string"}
	offset := Property{type = "integer"}
	version := Property{type = "integer"}
	return {
		{"fs.list", "List entries in /WORK.",
			{type = "object", properties = {"path" = path, "offset" = offset}, required = {"path"}}},
		{"fs.read", "Read base64 bytes and their version from /WORK.",
			{type = "object", required = {"path"}, properties = {
				"path" = path, "offset" = offset, "ifVersion" = version,
				"count" = {type = "integer"},
			}}},
		{"fs.write", "Write base64 bytes to /WORK. Use ifVersion=0 to create.",
			{type = "object", required = {"path", "contentBase64"}, properties = {
				"path" = path, "ifVersion" = version, "contentBase64" = {type = "string"},
				"uploadId" = {type = "integer"},
				"offset" = {type = "integer"},
				"final" = {type = "boolean"},
			}}},
	}
}

call_fs_tool :: proc(
	system: ^machine.Machine,
	pending: ^Pending_FS,
	paused: bool,
	call: Reply,
	name: string,
	args: json.Object,
) -> bool {
	if paused {
		return tool_error(call, "Resume the desktop before using the guest filesystem")
	}
	path, has_path := args["path"].(json.String)
	if !has_path || !fs_path(path) {
		return tool_error(call, "path must be an absolute FAT path in /WORK, without . or .. components")
	}
	request := machine.Workspace_Request{path = path}
	if name == "fs.write" {
		return fs_write(system, pending, call, request, args)
	}
	if !fs_read_arguments(name, args, &request) {
		return tool_error(call, "Invalid filesystem arguments. count must be 1 to 2048; ifVersion is a u32")
	}
	address, error := fs_address(system, pending != nil)
	if error != "" {
		return tool_error(call, error)
	}
	return fs_submit(system, pending, call, address, request)
}

@(private)
fs_path :: proc(path: string) -> bool {
	if len(path) < 5 || len(path) >= machine.WORKSPACE_PATH_BYTES || path[0] != '/' ||
	   !strings.equal_fold(path[1:5], "WORK") || (len(path) > 5 && path[5] != '/') || path[len(path)-1] == '/' {
		return false
	}
	relative := path[1:]
	depth := 0
	for component in strings.split_iterator(&relative, "/") {
		depth += 1
		if len(component) == 0 || len(component) > 40 || component == "." || component == ".." || depth > 16 {
			return false
		}
		for value in transmute([]byte)component {
			if value < 0x20 || value > 0x7e {
				return false
			}
		}
	}
	return true
}

@(private)
fs_read_arguments :: proc(name: string, args: json.Object, request: ^machine.Workspace_Request) -> bool {
	request.operation = .List if name == "fs.list" else .Read
	request.count = machine.WORKSPACE_READ_BYTES
	for key, value in args {
		valid := true
		switch key {
		case "path":
		case "offset":
			request.offset, valid = unsigned_argument(value, 0, machine.DISK_BYTES)
		case "count":
			request.count, valid = unsigned_argument(value, 1, machine.WORKSPACE_READ_BYTES)
			valid = valid && request.operation == .Read
		case "ifVersion":
			request.version, valid = unsigned_argument(value, 0, max(u32))
			request.check_version = true
			valid = valid && request.operation == .Read
		case:
			return false
		}
		if !valid {
			return false
		}
	}
	return true
}

@(private)
fs_guest_error :: proc(result: i32) -> string {
	switch result {
	case 0:
		return ""
	case -1:
		return "The guest path does not exist"
	case -3:
		return "The guest disk has insufficient space"
	case -4:
		return "The guest rejected the path or operation"
	case -5:
		return "The guest disk transfer failed"
	case -6:
		return "Version conflict. Read the current file version before retrying"
	case -8:
		return "The guest filesystem is unmounted or corrupt"
	}
	return fmt.tprintf("Guest filesystem error %d", result)
}

@(private)
fs_list_result :: proc(call: Reply, result: machine.Workspace_Reply) -> bool {
	Entry :: struct {
		name: string,
		directory: bool,
		size, version: u32,
	}
	if len(result.data) % machine.WORKSPACE_ENTRY_BYTES != 0 {
		return tool_error(call, "The guest returned an invalid directory page")
	}
	entries := make([]Entry, len(result.data) / machine.WORKSPACE_ENTRY_BYTES)
	for &entry, index in entries {
		record := result.data[index * machine.WORKSPACE_ENTRY_BYTES:][:machine.WORKSPACE_ENTRY_BYTES]
		name := record[:40]
		if end := bytes.index_byte(name, 0); end >= 0 {
			name = name[:end]
		}
		kind, _ := endian.get_u32(record[40:], .Little)
		entry.name = string(name)
		entry.directory = kind == 1
		entry.size, _ = endian.get_u32(record[44:], .Little)
		entry.version, _ = endian.get_u32(record[48:], .Little)
	}
	return tool_result(call, struct { entries: []Entry, nextOffset: u32 }{entries, result.size})
}

@(private)
fs_read_result :: proc(call: Reply, offset: u32, result: machine.Workspace_Reply) -> bool {
	content, err := base64.encode(result.data)
	if err != nil {
		return tool_error(call, "Could not encode the guest file bytes")
	}
	next := offset + u32(len(result.data))
	return tool_result(call, struct {
		contentBase64: string,
		offset, nextOffset, size, version: u32,
		eof: bool,
	}{content, offset, next, result.size, result.version, next >= result.size})
}
