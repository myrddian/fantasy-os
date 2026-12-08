/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"

// A sink copies or writes the response bytes before returning. It supplies its own delimiter.
Reply_Sink :: struct {
	data: rawptr,
	write: proc(data: rawptr, frame: []byte) -> bool,
}

Reply :: struct {
	id: json.Value,
	sink: Reply_Sink,
}

// The bridge forwards the desktop's original bytes once it has verified the response envelope.
response_matches :: proc(frame: []byte, id: json.Value) -> bool {
	value, parsed := read_json(frame)
	response, is_object := value.(json.Object)
	version, _ := response["jsonrpc"].(json.String)
	if !parsed || !is_object || version != "2.0" {
		return false
	}

	result, has_result := response["result"]
	error, has_error := response["error"]
	if has_result == has_error {
		return false
	}
	if has_result {
		if _, valid := result.(json.Object); !valid {
			return false
		}
	} else {
		detail, _ := error.(json.Object)
		_, has_code := detail["code"].(json.Integer)
		_, has_message := detail["message"].(json.String)
		if !has_code || !has_message {
			return false
		}
	}

	#partial switch expected in id {
	case json.Integer:
		actual, valid := response["id"].(json.Integer)
		return valid && actual == expected
	case json.String:
		actual, valid := response["id"].(json.String)
		return valid && actual == expected
	}
	return false
}

// A reply that would exceed the response cap is replaced by a small tool error with the same
// ID, so a large result never ends the session. The error always fits: an ID has at most 128
// bytes, and its escaped form stays below 800.
reply :: proc(call: Reply, result: $T) -> bool {
	data, err := json.marshal(struct {
		jsonrpc: string,
		id: json.Value,
		result: T,
	}{"2.0", call.id, result}, JSON_OPTIONS)
	if err != nil {
		return false
	}
	defer delete(data)
	if len(data) + 1 > MAX_RESPONSE_BYTES {
		return tool_error(call, oversize_message())
	}
	return write_frame(call, data)
}

oversize_message :: proc() -> string {
	return fmt.tprintf("The reply would exceed the %d-byte response cap", MAX_RESPONSE_BYTES)
}

rpc_error :: proc(call: Reply, code: int, message: string) -> bool {
	// An unknown or unusable request ID is represented by null on the wire.
	return send(call, struct {
		jsonrpc: string,
		id: json.Value,
		error: struct { code: int, message: string },
	}{"2.0", call.id, {code, message}})
}

send :: proc(call: Reply, response: any) -> bool {
	data, err := json.marshal(response, JSON_OPTIONS)
	if err != nil {
		return false
	}
	return write_frame(call, data)
}

write_frame :: proc(call: Reply, frame: []byte) -> bool {
	return len(frame) + 1 <= MAX_RESPONSE_BYTES && call.sink.write(call.sink.data, frame)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
