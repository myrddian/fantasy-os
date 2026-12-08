/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "base:runtime"
import "core:encoding/json"
import "core:strings"
import "core:unicode/utf8"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

MAX_FRAME_BYTES :: 16 * 1024
MAX_RESPONSE_BYTES :: 64 * 1024 // host-side only: a 64 x 64 frame_read of RGB fits (ruling G1-R6)
MAX_JSON_DEPTH :: 32
MAX_ID_BYTES :: 128
PROTOCOL_VERSION :: "2025-11-25"
SERVER_VERSION :: "0.4.0"
JSON_OPTIONS :: json.Marshal_Options{spec = .JSON, use_enum_names = true}

Lifecycle :: enum { Await_Initialize, Await_Initialized, Ready }

Server :: struct {
	system: ^machine.Machine,
	view: ^debugview.Debug_View,
	fs_pending: ^Pending_FS,
	attach: string,
	sink: Reply_Sink,
	lifecycle: Lifecycle,
}

finish_frame :: proc(server: ^Server, frame: []byte, oversized: bool) -> bool {
	runtime.DEFAULT_TEMP_ALLOCATOR_TEMP_GUARD()
	context.allocator = context.temp_allocator
	if oversized {
		return rpc_error(Reply{sink = server.sink}, -32700, "Frame exceeds 16384 bytes")
	}
	return handle_frame(server, frame)
}

read_json :: proc(frame: []byte) -> (json.Value, bool) {
	if !utf8.valid_string(string(frame)) {
		return {}, false
	}
	tokenizer := json.make_tokenizer(string(frame), .JSON, true)
	depth := 0
	for {
		token, err := json.get_token(&tokenizer)
		if err == .EOF {
			break
		}
		if err != .None {
			return {}, false
		}
		if token.kind == .EOF {
			break
		}
		#partial switch token.kind {
		case .Open_Brace, .Open_Bracket:
			depth += 1
			if depth > MAX_JSON_DEPTH {
				return {}, false
			}
		case .Close_Brace, .Close_Bracket:
			depth -= 1
			if depth < 0 {
				return {}, false
			}
		case .Integer:
			// Check the decimal spelling before Odin's parser converts it to i64.
			if !in_int64_range(token.text) {
				return {}, false
			}
		}
	}
	if depth != 0 {
		return {}, false
	}
	parser := json.make_parser(frame, .JSON, true, context.allocator)
	value, err := json.parse_value(&parser)
	return value, err == .None && parser.curr_token.kind == .EOF
}

in_int64_range :: proc(token: string) -> bool {
	bound := "9223372036854775807"
	digits := token
	if token[0] == '-' {
		bound = "9223372036854775808"
		digits = token[1:]
	}
	return len(digits) < len(bound) ||
		   len(digits) == len(bound) && strings.compare(digits, bound) <= 0
}

handle_frame :: proc(server: ^Server, frame: []byte) -> bool {
	value, parsed := read_json(frame)
	if !parsed {
		return rpc_error(Reply{sink = server.sink}, -32700, "Invalid or over-limit JSON")
	}

	request, is_object := value.(json.Object)
	version, _ := request["jsonrpc"].(json.String)
	method, is_method := request["method"].(json.String)
	if !is_object || version != "2.0" || !is_method || len(method) == 0 {
		return rpc_error(Reply{sink = server.sink}, -32600, "Invalid JSON-RPC request")
	}

	id, has_id := request["id"]
	call := Reply{id, server.sink}
	params, has_params := request["params"]
	arguments, is_params_object := params.(json.Object)
	if !has_id {
		if method == "notifications/initialized" && server.lifecycle == .Await_Initialized &&
		   (!has_params || is_params_object) {
			server.lifecycle = .Ready
		}
		return true
	}

	#partial switch request_id in id {
	case json.String:
		if len(request_id) > MAX_ID_BYTES {
			return rpc_error(Reply{sink = server.sink}, -32600, "Request ID is too long")
		}
	case json.Integer:
	case:
		return rpc_error(Reply{sink = server.sink}, -32600, "Request ID must be a string or integer")
	}

	if has_params && !is_params_object {
		return rpc_error(call, -32602, "Params must be an object")
	}
	if server.view != nil && method != "tools/call" {
		return rpc_error(call, -32601, "The desktop attach socket accepts tool calls")
	}

	switch method {
	case "initialize":
		return initialize(server, call, arguments)
	case "ping":
		return reply(call, struct {}{})
	}

	if server.lifecycle != .Ready {
		return rpc_error(call, -32002, "Complete MCP initialization before requesting tools")
	}
	switch method {
	case "tools/list":
		cursor, valid := arguments["cursor"].(json.String)
		if "cursor" in arguments && (!valid || cursor == "") {
			return rpc_error(call, -32602, "Invalid tool list cursor")
		}
		return list_tools(call, server.attach != "", cursor)
	case "tools/call":
		if server.attach != "" {
			name, _ := arguments["name"].(json.String)
			return forward_call(server.attach, call, frame, name == GUEST_RUN_TOOL || workbench_tool(name))
		}
		return call_tool(server, call, arguments)
	case:
		return rpc_error(call, -32601, "Method not found")
	}
}

initialize :: proc(server: ^Server, call: Reply, params: json.Object) -> bool {
	if server.lifecycle != .Await_Initialize {
		return rpc_error(call, -32600, "MCP session is already initialized")
	}
	requested_version, _ := params["protocolVersion"].(json.String)
	_, has_capabilities := params["capabilities"].(json.Object)
	client, has_client := params["clientInfo"].(json.Object)
	client_name, _ := client["name"].(json.String)
	client_version, _ := client["version"].(json.String)
	if len(requested_version) == 0 || !has_capabilities || !has_client ||
	   len(client_name) == 0 || len(client_version) == 0 {
		return rpc_error(call, -32602, "Expected protocolVersion, capabilities and clientInfo")
	}

	response := struct {
		protocolVersion: string,
		capabilities: struct { tools: struct {} },
		serverInfo: struct { name, version: string },
	}{
		protocolVersion = PROTOCOL_VERSION,
		serverInfo = {"cons32-live" if server.attach != "" else "cons32", SERVER_VERSION},
	}
	if !reply(call, response) {
		return false
	}
	server.lifecycle = .Await_Initialized
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
