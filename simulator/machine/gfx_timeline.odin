/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

// The Graphics V2 frame timeline (ABI v22, Inspection; plan rulings F15 to F21). The C calls
// re-walk a command set on demand and write only the caller's buffers, so nothing here changes
// device state or a snapshot.

// The list-bank space codes of cons32_gfx_read.
Gfx_Set :: enum u32 {
	Working = 8,
	Pending = 10,
	Active  = 12,
}

// Eight words in ABI order, so a slice of events is a slice of words. Kind: 0 FRAME_BASE,
// 1 COMMAND, 2 SKIPPED, 3 MEM_LATENCY, 4 MEM_TRANSFER. Band is 0xFFFFFFFF outside a band.
Gfx_Timeline_Event :: struct {
	start, duration, kind, index, header, band, bytes, spans: u32,
}

// Four words in ABI order, in quarter edges from the frame's start. Place is row << 16 | group.
Gfx_Timeline_Span :: struct {
	start, duration, kind, place: u32,
}

#assert(size_of(Gfx_Timeline_Event) == 4 * cpu.GFX_TIMELINE_EVENT_WORDS)
#assert(size_of(Gfx_Timeline_Span) == 4 * cpu.GFX_TIMELINE_SPAN_WORDS)

// The summary of a set: the validation code and index (zero when the set is valid), the frame cost
// C, the command edges, the bytes moved, the memory edges, the decoded commands and the events.
// The cursor is "now" as modelled: edge FRAME_COST - FRAME_REMAINING of the running frame, and
// it is present only for the active set while that frame runs (ruling F17).
Gfx_Timeline_Summary :: struct {
	code, index, cost, command_edges, bytes, memory_edges, decoded, events: u32,
	cursor:                                                                 Maybe(u32) `json:"cursor,omitempty"`,
}

@(private = "file")
FRAME_RUNNING :: 1

// Writes events first to first + len(events) - 1 of the set's timeline. Returns false on a V1
// machine or an absent set. An invalid set is ok with summary.code != 0 and no events.
gfx_timeline :: proc(
	system: ^Machine,
	set: Gfx_Set,
	first: int,
	events: []Gfx_Timeline_Event,
) -> (
	summary: Gfx_Timeline_Summary,
	written: int,
	ok: bool,
) {
	frame, is_v2 := inspect_gfx2(system)
	if !is_v2 || first < 0 {
		return {}, 0, false
	}
	words: [cpu.GFX_TIMELINE_SUMMARY_WORDS]u32
	window: [^]u32
	if len(events) > 0 {
		window = cast([^]u32)raw_data(events)
	}
	total := cpu.cons32_gfx_timeline(
		&system.devices[0], u32(set), u32(first), window, u32(len(events)), &words,
	)
	summary = {
		code = words[0], index = words[1], cost = words[2], command_edges = words[3],
		bytes = words[4], memory_edges = words[5], decoded = words[6], events = words[7],
	}
	if total == 0 && summary.code == 0 {
		return {}, 0, false
	}
	if set == .Active && frame.frame_state == FRAME_RUNNING && summary.cost == frame.frame_cost {
		summary.cursor = frame.frame_cost - frame.frame_remaining
	}
	written = max(0, min(int(total) - first, len(events)))
	return summary, written, true
}

// Writes spans first to first + len(spans) - 1 of one event's detail and returns the event's span
// count. Returns false on a V1 machine. An absent set, an invalid set and an event without detail
// all have total 0.
gfx_timeline_detail :: proc(
	system: ^Machine,
	set: Gfx_Set,
	event, first: int,
	spans: []Gfx_Timeline_Span,
) -> (
	total, written: int,
	ok: bool,
) {
	if event < 0 || first < 0 {
		return 0, 0, false
	}
	if _, is_v2 := inspect_gfx2(system); !is_v2 {
		return 0, 0, false
	}
	window: [^]u32
	if len(spans) > 0 {
		window = cast([^]u32)raw_data(spans)
	}
	count := cpu.cons32_gfx_timeline_detail(
		&system.devices[0], u32(set), u32(event), u32(first), window, u32(len(spans)),
	)
	return int(count), max(0, min(int(count) - first, len(spans))), true
}

// The index of the event whose [start, start + duration) holds the edge, or -1. Zero-length
// events never hold an edge. The events must be a window that starts at event 0.
gfx_timeline_event_at :: proc(events: []Gfx_Timeline_Event, edge: u32) -> int {
	for event, index in events {
		if edge >= event.start && edge - event.start < event.duration {
			return index
		}
	}
	return -1
}
