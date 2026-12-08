/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import "core:strconv"
import "core:strings"
import "core:unicode/utf8"
import "cons32:simulator/machine"

WORKBENCH_TOOL_COUNT :: 2
WORKBENCH_SEARCH :: "fs.search"
WORKBENCH_ELF :: "elf.inspect"

Workbench_View :: enum { Guest, Search, ELF }
Workbench_Run :: struct {
	view: Workbench_View,
	version: Maybe(u32),
}

workbench_tool :: proc(name: string) -> bool {
	return name == WORKBENCH_SEARCH || name == WORKBENCH_ELF
}

workbench_tools :: proc() -> [WORKBENCH_TOOL_COUNT]Tool {
	search := object_schema("path", "pattern")
	search.properties["path"] = {type = "string"}
	search.properties["pattern"] = {type = "string"}
	search.properties["offset"] = {type = "integer", minimum = 0}
	search.properties["ignoreCase"] = {type = "boolean"}
	elf := object_schema("path")
	elf.properties["path"] = {type = "string"}
	elf.properties["view"] = {type = "string"}
	elf.properties["offset"] = {type = "integer", minimum = 0}
	elf.properties["ifVersion"] = {type = "integer", minimum = 0}
	return {
		{WORKBENCH_SEARCH, "Search guest source in /WORK and return versioned matches in pages.", search},
		{WORKBENCH_ELF, "Read sections, symbols or relocations from a CONS-32 ELF object in /WORK.", elf},
	}
}

call_workbench :: proc(
	system: ^machine.Machine, pending: ^Pending_FS, paused: bool, call: Reply, name: string, args: json.Object,
) -> bool {
	if paused {
		return tool_error(call, "Resume the desktop before inspecting guest files")
	}
	path, ok := args["path"].(json.String)
	if !ok || !fs_path(path) {
		return tool_error(call, "path must be an absolute path in /WORK")
	}
	offset := u32(0)
	if "offset" in args {
		offset, ok = unsigned_argument(args["offset"], 0, max(u32) - 8)
		if !ok {
			return tool_error(call, "offset must be a nonnegative entry index")
		}
	}
	view, program, arguments, error := workbench_arguments(name, path, args, offset)
	if error != "" {
		return tool_error(call, error)
	}
	address, address_error := fs_address(system, pending != nil)
	if address_error != "" {
		return tool_error(call, address_error)
	}
	if machine.workspace_version(system) < 3 {
		return tool_error(call, "This tool needs a kernel with workspace ABI version 3 or later")
	}
	packed: [GUEST_RUN_ARGS_BYTES]byte
	size := 0
	for argument in arguments {
		if len(argument) >= len(packed) - size {
			return tool_error(call, "The guest command arguments are too long")
		}
		size += copy(packed[size:], argument) + 1
	}
	machine.workspace_stage_run(system, address, "/WORK", packed[:size])
	request := machine.Workspace_Request{operation = .Run, path = program,
		offset = GUEST_RUN_DEFAULT_MS, count = u32(size)}
	return fs_submit(system, pending, call, address, request, view)
}

@(private)
workbench_arguments :: proc(name, path: string, args: json.Object, offset: u32) -> (
	Workbench_Run, string, []string, string,
) {
	index := fmt.tprintf("%d", offset)
	if name == WORKBENCH_SEARCH {
		pattern, valid := args["pattern"].(json.String)
		if !valid || len(pattern) == 0 || len(pattern) > 512 || strings.index_byte(pattern, 0) >= 0 {
			return {}, "", nil, "pattern must contain 1 to 512 bytes without NUL"
		}
		flags := "-m"
		for key, value in args {
			switch key {
			case "path", "pattern", "offset":
			case "ignoreCase":
				ignore, ok := value.(json.Boolean)
				if !ok {
					return {}, "", nil, "ignoreCase must be boolean"
				}
				if ignore {
					flags = "-im"
				}
			case:
				return {}, "", nil, "Unexpected fs.search argument"
			}
		}
		arguments := make([]string, 4)
		copy(arguments, []string{flags, path, pattern, index})
		return {view = .Search}, "/BIN/SEARCH", arguments, ""
	}
	return elf_arguments(path, args, index)
}

workbench_result :: proc(call: Reply, run: Workbench_Run, result: machine.Workspace_Reply) -> bool {
	if result.result != 0 {
		return tool_error(call, fmt.tprintf("Could not start the guest tool: %s", fs_guest_error(result.result)))
	}
	if result.version & 2 != 0 {
		return tool_error(call, "Guest inspection timed out")
	}
	if result.size != 0 {
		return tool_error(call, strings.trim_space(machine.console_output_text(result.data)))
	}
	if result.version & 1 != 0 {
		return tool_error(call, "Guest inspection response exceeded its page limit")
	}
	lines := strings.split(string(result.data), "\n", context.temp_allocator)
	if len(lines) < 2 || lines[len(lines) - 1] != "" {
		return tool_error(call, "The guest returned an incomplete inspection page")
	}
	if run.view == .Search {
		return search_result(call, lines[:len(lines) - 1])
	}
	return elf_result(call, run, lines[:len(lines) - 1])
}

@(private)
parse_workbench_word :: proc(text: string) -> (u32, bool) {
	value, ok := strconv.parse_u64_of_base(text, 10)
	return u32(value), ok && value <= u64(max(u32))
}

@(private)
unhex_workbench :: proc(text: string) -> (string, bool) {
	if len(text) % 2 != 0 {
		return "", false
	}
	bytes := make([]byte, len(text) / 2)
	for &byte, i in bytes {
		value, ok := strconv.parse_u64_of_base(text[2 * i:][:2], 16)
		if !ok || value > 255 {
			return "", false
		}
		byte = u8(value)
	}
	if utf8.valid_string(string(bytes)) {
		return string(bytes), true
	}
	return machine.console_output_text(bytes), true
}

@(private)
search_result :: proc(call: Reply, lines: []string) -> bool {
	Match :: struct {
		path: string,
		line, version: u32,
		text: string,
		truncated: bool,
	}
	footer := strings.split(lines[len(lines) - 1], "\t", context.temp_allocator)
	if len(footer) != 2 || footer[0] != "NEXT" {
		return tool_error(call, "The guest returned an invalid search cursor")
	}
	next, valid := parse_workbench_word(footer[1])
	if !valid {
		return tool_error(call, "The guest returned an invalid search cursor")
	}
	matches := make([]Match, len(lines) - 1)
	for line, i in lines[:len(lines) - 1] {
		parts := strings.split(line, "\t", context.temp_allocator)
		if len(parts) != 6 || parts[0] != "M" || !fs_path(parts[4]) {
			return tool_error(call, "The guest returned an invalid search match")
		}
		version, version_ok := parse_workbench_word(parts[1])
		number, line_ok := parse_workbench_word(parts[2])
		text, text_ok := unhex_workbench(parts[5])
		if !version_ok || !line_ok || !text_ok || (parts[3] != "0" && parts[3] != "1") {
			return tool_error(call, "The guest returned an invalid search match")
		}
		matches[i] = {parts[4], number, version, text, parts[3] == "1"}
	}
	return workbench_reply(call, "Versioned source search page",
		struct { matches: []Match, nextOffset: u32 }{matches, next})
}

@(private)
workbench_reply :: proc(call: Reply, summary: string, result: $T) -> bool {
	return reply(call, struct {
		content: [1]Text_Content,
		structuredContent: T,
		isError: bool,
	}{{{"text", summary}}, result, false})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
