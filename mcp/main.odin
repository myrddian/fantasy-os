package mcp

import "core:encoding/json"
import "core:fmt"
import "core:io"
import "core:mem"
import "core:os"
import "core:strings"
import "core:unicode/utf8"
import "cons32:microcode"
import "cons32:native"
import "cons32:simulator/machine"

MAX_FRAME_BYTES :: 16 * 1024
MAX_RESPONSE_BYTES :: 8 * 1024
MAX_JSON_DEPTH :: 32
MAX_ID_BYTES :: 128
PROTOCOL_VERSION :: "2025-11-25"
SERVER_VERSION :: "0.4.0"
JSON_OPTIONS :: json.Marshal_Options{spec = .JSON, use_enum_names = true}

Lifecycle :: enum { Await_Initialize, Await_Initialized, Ready }

Server :: struct {
	system: machine.Machine,
	lifecycle: Lifecycle,
}

main :: proc() {
	if len(os.args) > 2 || (len(os.args) == 2 && os.args[1] == "") {
		fmt.eprintln("Usage: cons32-mcp [PROGRAM.c32u | PROGRAM.c32n]")
		os.exit(2)
	}
	server: Server
	if !machine.init(&server.system) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		os.exit(1)
	}
	if len(os.args) == 2 && !load_program_file(&server.system, os.args[1]) {
		machine.destroy(&server.system)
		os.exit(1)
	}
	ok := read_stdio(&server)
	machine.destroy(&server.system)
	if !ok {
		fmt.eprintln("MCP stdio session ended with an I/O or serialization error")
		os.exit(1)
	}
}

load_program_file :: proc(system: ^machine.Machine, path: string) -> bool {
	file, err := os.open(path)
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
		return false
	}
	defer os.close(file)
	data, allocation_error := make([]byte, native.MAX_IMAGE_BYTES + 1)
	if allocation_error != nil {
		fmt.eprintln("Could not allocate the program image buffer")
		return false
	}
	defer delete(data)
	count, read_error := os.read_full(file, data)
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return false
	}
	if _, version := native.unpack(data[:count]); version != 0 {
		if !machine.load_native(system, data[:count]) {
			fmt.eprintfln("%s: invalid CONS-32 native image", path)
			return false
		}
		return true
	}
	program, valid := microcode.read_image(data[:count])
	if !valid || !machine.load_program(system, &program) {
		fmt.eprintfln("%s: invalid CONS-32 microprogram image", path)
		return false
	}
	return true
}

read_stdio :: proc(server: ^Server) -> bool {
	chunk: [4096]byte
	frame: [MAX_FRAME_BYTES]byte
	count := 0
	oversized := false

	for {
		size, err := os.read(os.stdin, chunk[:])
		for value in chunk[:size] {
			if value == '\n' {
				if !finish_frame(server, frame[:count], oversized) {
					return false
				}
				count, oversized = 0, false
			} else if count < len(frame) {
				frame[count] = value
				count += 1
			} else {
				oversized = true
			}
		}
		if err == io.Error.EOF || size == 0 && err == nil {
			if oversized || count > 0 {
				return finish_frame(server, nil, oversized)
			}
			return true
		}
		if err != nil {
			return false
		}
	}
}

finish_frame :: proc(server: ^Server, frame: []byte, oversized: bool) -> bool {
	context.allocator = context.temp_allocator
	defer mem.free_all(context.allocator)
	if oversized {
		return rpc_error({}, -32700, "Frame exceeds 16384 bytes")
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
		return rpc_error({}, -32700, "Invalid or over-limit JSON")
	}

	request, is_object := value.(json.Object)
	version, _ := request["jsonrpc"].(json.String)
	method, is_method := request["method"].(json.String)
	if !is_object || version != "2.0" || !is_method || len(method) == 0 {
		return rpc_error({}, -32600, "Invalid JSON-RPC request")
	}

	id, has_id := request["id"]
	params, has_params := request["params"]
	arguments, is_params_object := params.(json.Object)
	if !has_id {
		if method == "notifications/initialized" && server.lifecycle == .Await_Initialized &&
		   (!has_params || is_params_object) {
			server.lifecycle = .Ready
		}
		return true
	}

	#partial switch id in id {
	case json.String:
		if len(id) > MAX_ID_BYTES {
			return rpc_error({}, -32600, "Request ID is too long")
		}
	case json.Integer:
	case:
		return rpc_error({}, -32600, "Request ID must be a string or integer")
	}

	if has_params && !is_params_object {
		return rpc_error(id, -32602, "Params must be an object")
	}

	switch method {
	case "initialize":
		return initialize(server, id, arguments)
	case "ping":
		return reply(id, struct {}{})
	}

	if server.lifecycle != .Ready {
		return rpc_error(id, -32002, "Complete MCP initialization before requesting tools")
	}
	switch method {
	case "tools/list":
		if _, has_cursor := arguments["cursor"]; has_cursor {
			return rpc_error(id, -32602, "This tool list has no cursor")
		}
		return list_tools(id)
	case "tools/call":
		return call_tool(server, id, arguments)
	case:
		return rpc_error(id, -32601, "Method not found")
	}
}

initialize :: proc(server: ^Server, id: json.Value, params: json.Object) -> bool {
	if server.lifecycle != .Await_Initialize {
		return rpc_error(id, -32600, "MCP session is already initialized")
	}
	requested_version, _ := params["protocolVersion"].(json.String)
	_, has_capabilities := params["capabilities"].(json.Object)
	client, has_client := params["clientInfo"].(json.Object)
	client_name, _ := client["name"].(json.String)
	client_version, _ := client["version"].(json.String)
	if len(requested_version) == 0 || !has_capabilities || !has_client ||
	   len(client_name) == 0 || len(client_version) == 0 {
		return rpc_error(id, -32602, "Expected protocolVersion, capabilities and clientInfo")
	}

	response := struct {
		protocolVersion: string,
		capabilities: struct { tools: struct {} },
		serverInfo: struct { name, version: string },
	}{
		protocolVersion = PROTOCOL_VERSION,
		serverInfo = {"cons32", SERVER_VERSION},
	}
	if !reply(id, response) {
		return false
	}
	server.lifecycle = .Await_Initialized
	return true
}

// A reply that would exceed the response cap is replaced by a small tool error with the same
// ID, so a large result never ends the session. The error always fits: an ID has at most 128
// bytes, and its escaped form stays below 800.
reply :: proc(id: json.Value, result: $T) -> bool {
	data, err := json.marshal(struct {
		jsonrpc: string,
		id: json.Value,
		result: T,
	}{"2.0", id, result}, JSON_OPTIONS)
	if err != nil {
		return false
	}
	defer delete(data)
	if len(data) + 1 > MAX_RESPONSE_BYTES {
		return tool_error(id, oversize_message())
	}
	return write_frame(data)
}

oversize_message :: proc() -> string {
	return fmt.tprintf("The reply would exceed the %d-byte response cap", MAX_RESPONSE_BYTES)
}

rpc_error :: proc(id: json.Value, code: int, message: string) -> bool {
	// An unknown or unusable request ID is represented by null on the wire.
	return send(struct {
		jsonrpc: string,
		id: json.Value,
		error: struct { code: int, message: string },
	}{"2.0", id, {code, message}})
}

send :: proc(response: any) -> bool {
	data, err := json.marshal(response, JSON_OPTIONS)
	if err != nil {
		return false
	}
	return write_frame(data)
}

// Writes one newline-terminated frame, or fails when it exceeds the response cap.
write_frame :: proc(data: []byte) -> bool {
	if len(data) + 1 > MAX_RESPONSE_BYTES {
		return false
	}
	_, write_err := os.write(os.stdout, data)
	if write_err != nil {
		return false
	}
	_, newline_err := os.write(os.stdout, []byte{'\n'})
	return newline_err == nil
}
