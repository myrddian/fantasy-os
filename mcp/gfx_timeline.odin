/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// gfx_timeline and gfx_timeline_detail (frame timeline plan, rulings F15 to F21): the modelled
// Graphics V2 frame as a list of events and, for one event, its spans. Both read device state
// only, never advance clocks and change nothing. The numbers are the cost model's, not physical
// time. A reply is a page of at most 256 events or 512 spans, so it fits the 64 KiB response cap.

GFX_TIMELINE_TOOL_COUNT :: 2
MAX_TIMELINE_EVENTS :: 256
MAX_TIMELINE_SPANS :: 512
MAX_TIMELINE_EVENT :: cpu.GFX_TIMELINE_EVENTS_MAX - 1

@(rodata)
GFX_SETS := [?]string{"active", "pending", "working"}

gfx_timeline_tools :: proc() -> [GFX_TIMELINE_TOOL_COUNT]Tool {
	events := object_schema()
	events.properties["set"] = {type = "string", enum_values = GFX_SETS[:]}
	events.properties["first"] = {type = "integer", minimum = 0, maximum = cpu.GFX_TIMELINE_EVENTS_MAX}
	events.properties["count"] = {type = "integer", minimum = 1, maximum = MAX_TIMELINE_EVENTS}
	spans := object_schema("event")
	spans.properties["set"] = {type = "string", enum_values = GFX_SETS[:]}
	spans.properties["event"] = {type = "integer", minimum = 0, maximum = MAX_TIMELINE_EVENT}
	spans.properties["first"] = {type = "integer", minimum = 0, maximum = cpu.GFX_TIMELINE_SPANS_MAX}
	spans.properties["count"] = {type = "integer", minimum = 1, maximum = MAX_TIMELINE_SPANS}
	return {
		{"gfx_timeline", "Graphics V2 only. A page of up to 256 events of the modelled frame timeline of " +
			"a command set (set active, pending or working), in edges from the frame's start, with a " +
			"summary. Modelled cost, not physical time.", events},
		{"gfx_timeline_detail", "Graphics V2 only. A page of up to 512 spans inside one timeline event, " +
			"in quarter edges from the frame's start. Modelled cost, not physical time.", spans},
	}
}

gfx_timeline_tool :: proc(name: string) -> bool {
	return name == "gfx_timeline" || name == "gfx_timeline_detail"
}

Timeline_Request :: struct {
	set:                  machine.Gfx_Set,
	event, first, count: int,
}

// Reads set, first, count and, for the detail tool, the required event. The message is empty when
// the arguments are valid.
timeline_request :: proc(arguments: json.Object, detail: bool) -> (request: Timeline_Request, message: string) {
	limit := MAX_TIMELINE_SPANS if detail else MAX_TIMELINE_EVENTS
	request.set, request.count = .Active, limit
	given := 0
	if value, has := arguments["set"]; has {
		name, is_string := value.(json.String)
		switch {
		case !is_string:
			return {}, "set must be active, pending or working"
		case name == "active":
		case name == "pending":
			request.set = .Pending
		case name == "working":
			request.set = .Working
		case:
			return {}, "set must be active, pending or working"
		}
		given += 1
	}
	read :: proc(arguments: json.Object, key: string, maximum: u32, given: ^int) -> (int, bool) {
		value, has := arguments[key]
		if !has {
			return 0, true
		}
		number, valid := unsigned_argument(value, 0, maximum)
		given^ += 1
		return int(number), valid
	}
	first_max := u32(cpu.GFX_TIMELINE_SPANS_MAX if detail else cpu.GFX_TIMELINE_EVENTS_MAX)
	ok: bool
	if request.first, ok = read(arguments, "first", first_max, &given); !ok {
		return {}, fmt.tprintf("first must be an integer from 0 to %d", first_max)
	}
	if "count" in arguments {
		if request.count, ok = read(arguments, "count", u32(limit), &given); !ok || request.count < 1 {
			return {}, fmt.tprintf("count must be an integer from 1 to %d", limit)
		}
	}
	if detail {
		if request.event, ok = read(arguments, "event", MAX_TIMELINE_EVENT, &given); !ok || "event" not_in arguments {
			return {}, fmt.tprintf("event is a required integer from 0 to %d", MAX_TIMELINE_EVENT)
		}
	}
	if len(arguments) != given {
		return {}, "Unknown argument"
	}
	return request, ""
}

// {"summary":{...},"first":n,"events":[...]}. Band is left out outside a band, and an event of
// the frame or memory spans has no index, opcode, header or band either.
write_timeline_json :: proc(
	out: ^strings.Builder,
	summary: machine.Gfx_Timeline_Summary,
	first: int,
	events: []machine.Gfx_Timeline_Event,
) {
	fmt.sbprintf(
		out,
		`{{"summary":{{"code":%d,"index":%d,"cost":%d,"command_edges":%d,"bytes":%d,"memory_edges":%d,` +
		`"decoded":%d,"events":%d`,
		summary.code, summary.index, summary.cost, summary.command_edges, summary.bytes,
		summary.memory_edges, summary.decoded, summary.events,
	)
	if cursor, has := summary.cursor.?; has {
		fmt.sbprintf(out, `,"cursor":%d`, cursor)
	}
	fmt.sbprintf(out, `}},"first":%d,"events":[`, first)
	for event, i in events {
		kind := machine.EVENT_KINDS[event.kind] if event.kind < len(machine.EVENT_KINDS) else "?"
		fmt.sbprintf(out, `{{"event":%d,"start":%d,"duration":%d,"kind":"%s"`, first + i, event.start, event.duration, kind)
		if event.kind == 1 || event.kind == 2 {
			fmt.sbprintf(
				out, `,"index":%d,"opcode":"%s","header":%d`, event.index,
				machine.gfx_opcode_name(event.header >> 24), event.header,
			)
			if event.band != 0xffff_ffff {
				fmt.sbprintf(out, `,"band":%d`, event.band)
			}
		}
		fmt.sbprintf(out, `,"bytes":%d,"spans":%d}}`, event.bytes, event.spans)
		strings.write_byte(out, ',' if i + 1 < len(events) else ']')
	}
	if len(events) == 0 {
		strings.write_byte(out, ']')
	}
	strings.write_byte(out, '}')
}

// {"total":n,"first":n,"spans":[{"start_q","duration_q","kind","row","group"}]}; row and group
// appear only on the spans that have them.
write_detail_json :: proc(out: ^strings.Builder, total, first: int, spans: []machine.Gfx_Timeline_Span) {
	fmt.sbprintf(out, `{{"total":%d,"first":%d,"spans":[`, total, first)
	for span, i in spans {
		kind := machine.SPAN_KINDS[span.kind] if span.kind < len(machine.SPAN_KINDS) else "?"
		fmt.sbprintf(out, `{{"start_q":%d,"duration_q":%d,"kind":"%s"`, span.start, span.duration, kind)
		if span.kind == 3 || span.kind == 4 {
			fmt.sbprintf(out, `,"row":%d`, span.place >> 16)
		}
		if span.kind == 4 {
			fmt.sbprintf(out, `,"group":%d`, span.place & 0xffff)
		}
		strings.write_byte(out, '}')
		if i + 1 < len(spans) {
			strings.write_byte(out, ',')
		}
	}
	strings.write_string(out, "]}")
}

absent_set_message :: proc(set: machine.Gfx_Set) -> string {
	if set == .Pending {
		return "The pending set is absent: it exists only while a commit is validating or pending"
	}
	return "The set is absent"
}

call_gfx_timeline :: proc(system: ^machine.Machine, call: Reply, name: string, arguments: json.Object) -> bool {
	detail := name == "gfx_timeline_detail"
	request, message := timeline_request(arguments, detail)
	if message != "" {
		return tool_error(call, message)
	}
	if _, is_v2 := machine.inspect_gfx2(system); !is_v2 {
		return tool_error(call, "Graphics V2 only")
	}
	out: strings.Builder
	defer strings.builder_destroy(&out)
	if detail {
		if _, _, present := machine.gfx_timeline(system, request.set, 0, nil); !present {
			return tool_error(call, absent_set_message(request.set))
		}
		spans := make([]machine.Gfx_Timeline_Span, request.count)
		defer delete(spans)
		total, written, _ := machine.gfx_timeline_detail(system, request.set, request.event, request.first, spans)
		write_detail_json(&out, total, request.first, spans[:written])
		return structured_reply(call, strings.to_string(out))
	}
	events := make([]machine.Gfx_Timeline_Event, request.count)
	defer delete(events)
	summary, written, ok := machine.gfx_timeline(system, request.set, request.first, events)
	if !ok {
		return tool_error(call, absent_set_message(request.set))
	}
	write_timeline_json(&out, summary, request.first, events[:written])
	return structured_reply(call, strings.to_string(out))
}
