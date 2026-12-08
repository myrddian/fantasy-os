/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:bytes"
import "core:encoding/base64"
import "core:encoding/endian"
import "core:encoding/json"
import "core:fmt"
import "core:strings"
import "cons32:simulator/machine"

FS_TOOL_COUNT :: 3
FS_METADATA_TOOL_COUNT :: 2
FS_WRITE_CHUNK :: 8192
// A run-length budget: the kernel reaches its workspace after about 15 M clocks, so about twice that.
FS_BOOT_BUDGET :: 31_000_000
FS_BUDGET :: 40_000_000
FS_CLOCK_CHUNK :: 32_768

fs_tool :: proc(name: string) -> bool {
	return name == "fs.list" || name == "fs.read" || name == "fs.write" ||
	       name == "fs.stat" || name == "fs.mkdir"
}

fs_tools :: proc() -> [FS_TOOL_COUNT]Tool {
	path := Property{type = "string"}
	offset := Property{type = "integer"}
	version := Property{type = "integer"}
	list := object_schema("path")
	list.properties["path"], list.properties["offset"] = path, offset
	read := object_schema("path")
	read.properties["path"], read.properties["offset"], read.properties["ifVersion"] = path, offset, version
	read.properties["count"] = {type = "integer"}
	write := object_schema("path", "contentBase64")
	write.properties["path"], write.properties["ifVersion"], write.properties["offset"] = path, version, offset
	write.properties["contentBase64"] = {type = "string"}
	write.properties["uploadId"] = {type = "integer"}
	write.properties["final"] = {type = "boolean"}
	return {
		{"fs.list", "List entries in /WORK.", list},
		{"fs.read", "Read base64 bytes and their version from /WORK.", read},
		{"fs.write", "Write base64 bytes to /WORK. Use ifVersion=0 to create.", write},
	}
}

fs_metadata_tools :: proc() -> [FS_METADATA_TOOL_COUNT]Tool {
	path := object_schema("path")
	path.properties["path"] = {type = "string"}
	return {
		{"fs.stat", "Read the type, size and version of a guest path in /WORK.", path},
		{"fs.mkdir", "Ensure a directory exists below /WORK. The parent must exist.", path},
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
	if name == "fs.stat" || name == "fs.mkdir" {
		if len(args) != 1 || (name == "fs.mkdir" && len(path) == 5) {
			return tool_error(call, "Provide only a workspace path. New directories must be below /WORK")
		}
		request.operation = .Stat if name == "fs.stat" else .Mkdir
	} else if !fs_read_arguments(name, args, &request) {
		return tool_error(call, "Invalid filesystem arguments. count must be 1 to 2048; ifVersion is a u32")
	}
	address, error := fs_address(system, pending != nil)
	if error != "" {
		return tool_error(call, error)
	}
	if (request.operation == .Stat || request.operation == .Mkdir) && machine.workspace_version(system) < 2 {
		return tool_error(call, "This filesystem tool needs a kernel with workspace ABI version 2")
	}
	return fs_submit(system, pending, call, address, request)
}

@(private)
fs_path :: proc(path: string) -> bool {
	return len(path) >= 5 && strings.equal_fold(path[1:5], "WORK") &&
	       (len(path) == 5 || path[5] == '/') && guest_path(path)
}

@(private)
guest_path :: proc(path: string) -> bool {
	if path == "/" {
		return true
	}
	if len(path) < 2 || len(path) >= machine.WORKSPACE_PATH_BYTES || path[0] != '/' || path[len(path)-1] == '/' {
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
	case -2:
		return "A file already exists at the guest path"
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
