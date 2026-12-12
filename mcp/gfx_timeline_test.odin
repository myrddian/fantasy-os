/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:strings"
import "core:testing"
import "cons32:simulator/machine"

// Task 4 of the frame timeline: the two MCP tools, their page limits and their V1 refusal.

@(private = "file")
capture :: proc(data: rawptr, frame: []byte) -> bool {
	text := cast(^[dynamic]byte)data
	clear(text)
	append(text, ..frame)
	return true
}

@(private = "file")
parse_arguments :: proc(text: string) -> json.Object {
	value, _ := json.parse_string(text)
	return value.(json.Object)
}

@(test)
timeline_reply_fits :: proc(t: ^testing.T) {
	context.allocator = context.temp_allocator
	most := max(u32)
	events: [256]machine.Gfx_Timeline_Event
	for &event in events {
		event = {most, most, 4, most, 0x35ff_ffff, most, most, most}
	}
	summary := machine.Gfx_Timeline_Summary{most, most, most, most, most, most, most, most, most}
	builder: strings.Builder
	write_timeline_json(&builder, summary, int(most), events[:])
	sent: [dynamic]byte
	call := Reply{json.Integer(1), {&sent, capture}}
	testing.expect(t, structured_reply(call, strings.to_string(builder)))
	testing.expect(t, len(sent) > 0 && len(sent) + 1 <= MAX_RESPONSE_BYTES)
	testing.expect(t, strings.contains(string(sent[:]), `"isError":false`))

	spans: [512]machine.Gfx_Timeline_Span
	for &span in spans {
		span = {most, most, 8, most}
	}
	detail: strings.Builder
	write_detail_json(&detail, int(most), int(most), spans[:])
	testing.expect(t, structured_reply(call, strings.to_string(detail)))
	testing.expect(t, len(sent) + 1 <= MAX_RESPONSE_BYTES)
	testing.expect(t, strings.contains(string(sent[:]), `"isError":false`))

	_, message := timeline_request(parse_arguments(`{"count":257}`), false)
	testing.expect(t, strings.contains(message, "256"), message)
	_, message = timeline_request(parse_arguments(`{"event":1,"count":513}`), true)
	testing.expect(t, strings.contains(message, "512"), message)
	request: Timeline_Request
	request, message = timeline_request(parse_arguments(`{"set":"pending","first":4}`), false)
	testing.expect_value(t, message, "")
	testing.expect_value(t, request.set, machine.Gfx_Set.Pending)
	testing.expect_value(t, request.count, 256)
	_, message = timeline_request(parse_arguments(`{}`), true)
	testing.expect(t, message != "")
}

@(test)
timeline_tool_v1 :: proc(t: ^testing.T) {
	context.allocator = context.temp_allocator
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	sent: [dynamic]byte
	call := Reply{json.Integer(1), {&sent, capture}}
	for entry in ([2]struct{name, arguments: string}{
		{"gfx_timeline", `{}`}, {"gfx_timeline_detail", `{"event":1}`},
	}) {
		testing.expect(t, call_gfx_timeline(&system, call, entry.name, parse_arguments(entry.arguments)), entry.name)
		text := string(sent[:])
		testing.expect(t, strings.contains(text, `"isError":true`), text)
		testing.expect(t, strings.contains(text, "Graphics V2 only"), text)
		testing.expect(t, !strings.contains(text, "structuredContent"), text)
	}
}
