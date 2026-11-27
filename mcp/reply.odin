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
