/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import "core:strings"
import "core:time"
import "cons32:simulator/machine"

GUEST_RUN_TOOL :: "guest.run"
GUEST_RUN_WALL :: 120 * time.Second
GUEST_RUN_DEFAULT_MS :: 30_000
GUEST_RUN_MAX_MS :: 60_000
GUEST_RUN_ARGS_BYTES :: machine.WORKSPACE_READ_BYTES - machine.WORKSPACE_PATH_BYTES

guest_run_tool :: proc() -> Tool {
	schema := object_schema("path")
	schema.properties["path"] = {type = "string"}
	schema.properties["cwd"] = {type = "string"}
	schema.properties["args"] = {type = "array", items = Item{type = "string"}}
	schema.properties["timeoutMs"] = {type = "integer", minimum = 1, maximum = GUEST_RUN_MAX_MS}
	schema.properties["logPath"] = {type = "string"}
	schema.properties["ifLogVersion"] = {type = "integer"}
	return {GUEST_RUN_TOOL, "Run a native guest program or Lisp source file and capture its text and exit code.", schema}
}

call_guest_run :: proc(
	system: ^machine.Machine, pending: ^Pending_FS, paused: bool, call: Reply, args: json.Object,
) -> bool {
	if paused {
		return tool_error(call, "Resume the desktop before running a guest program")
	}
	path, has_path := args["path"].(json.String)
	if !has_path || path == "/" || !guest_path(path) {
		return tool_error(call, "path must be an absolute guest program path")
	}
	request := machine.Workspace_Request{operation = .Run, path = path, offset = GUEST_RUN_DEFAULT_MS}
	cwd := "/WORK"
	log: string
	log_version: u32
	packed: [GUEST_RUN_ARGS_BYTES]byte
	for key, value in args {
		switch key {
		case "path":
		case "cwd":
			value, ok := value.(json.String)
			if !ok || !guest_path(value) {
				return tool_error(call, "cwd must be an absolute guest directory path")
			}
			cwd = value
		case "args":
			size, ok := pack_guest_args(value, packed[:])
			if !ok {
				return tool_error(call, "args must be strings without NUL and fit in 1792 bytes including terminators")
			}
			request.count = size
		case "timeoutMs":
			ms, ok := unsigned_argument(value, 1, GUEST_RUN_MAX_MS)
			if !ok {
				return tool_error(call, "timeoutMs must be an integer from 1 to 60000 guest milliseconds")
			}
			request.offset = ms
		case "logPath":
			log_path, ok := value.(json.String)
			if !ok || len(log_path) <= 5 || !fs_path(log_path) {
				return tool_error(call, "logPath must name a file below /WORK")
			}
			log = log_path
		case "ifLogVersion":
			version, ok := unsigned_argument(value, 0, max(u32))
			if !ok {
				return tool_error(call, "ifLogVersion must be a u32")
			}
			log_version = version
		case:
			return tool_error(call, "Unexpected guest.run argument")
		}
	}
	if "ifLogVersion" in args && log == "" {
		return tool_error(call, "ifLogVersion requires logPath")
	}
	address, error := fs_address(system, pending != nil)
	if error != "" {
		return tool_error(call, error)
	}
	if machine.workspace_version(system) < 3 {
		return tool_error(call, "guest.run needs a kernel with workspace ABI version 3")
	}
	if log != "" {
		if !machine.workspace_has_log(system, address) {
			return tool_error(call, "guest.run logPath needs a kernel with workspace ABI version 4")
		}
		machine.workspace_stage_log(system, address, log, log_version)
		request.check_version = true
	}
	machine.workspace_stage_run(system, address, cwd, packed[:request.count])
	return fs_submit(system, pending, call, address, request)
}

@(private)
pack_guest_args :: proc(args: json.Value, target: []byte) -> (u32, bool) {
	arguments, ok := args.(json.Array)
	if !ok {
		return 0, false
	}
	length := 0
	for value in arguments {
		word, valid := value.(json.String)
		if !valid || len(word) >= len(target) - length || strings.index_byte(word, 0) >= 0 {
			return 0, false
		}
		length += copy(target[length:], word)
		target[length] = 0
		length += 1
	}
	return u32(length), true
}

guest_run_result :: proc(system: ^machine.Machine, call: Reply, address: u32, result: machine.Workspace_Reply) -> bool {
	switch result.result {
	case 0:
	case -9:
		return tool_error(call, "The guest file is not a runnable native program")
	case -10:
		if len(result.data) != 0 {
			return tool_error(call, strings.trim_space(machine.console_output_text(result.data)))
		}
		return tool_error(call, "The guest loader could not resolve a program symbol")
	case:
		return tool_error(call, fmt.tprintf("Could not launch guest program: %s", fs_guest_error(result.result)))
	}
	Exit :: struct {
		exitCode: i32,
		output: string,
		truncated, timedOut: bool,
		checkpoint: machine.Disk_Checkpoint,
		log: Maybe(Run_Log) `json:"log,omitempty"`,
	}
	exit := Exit{
		i32(result.size), machine.console_output_text(result.data),
		result.version & 1 != 0, result.version & 2 != 0, machine.checkpoint_disk(system), nil,
	}
	if result.version & 4 != 0 {
		log, valid := machine.workspace_log_reply(system, address)
		if !valid {
			return tool_error(call, "The guest returned an invalid run log receipt")
		}
		exit.log = Run_Log{
			log.path, log.result == 0, log.version, log.length, log.truncated, fs_guest_error(log.result),
		}
	}
	display := exit.output
	if len(display) == 0 || len(display) > 1400 {
		display = fmt.tprintf("Guest program exited with code %d. See structuredContent.output.", exit.exitCode)
	}
	return reply(call, struct {
		content: [1]Text_Content,
		structuredContent: Exit,
		isError: bool,
	}{{{"text", display}}, exit, false})
}

Run_Log :: struct {
	path: string,
	written: bool,
	version, size: u32,
	truncated: bool,
	error: string `json:"error,omitempty"`,
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
