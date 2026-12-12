/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:testing"

// Task 3 of the frame timeline: the Odin side of cons32_gfx_timeline and its detail call.

@(private = "file")
fill_machine :: proc(t: ^testing.T, system: ^Machine) -> bool {
	if !testing.expect(t, init(system, config = V2_MIN_CONFIG)) {
		return false
	}
	if !testing.expect(t, load_native(system, V2_FILL_IMAGE)) {
		destroy(system)
		return false
	}
	return true
}

// Runs one edge at a time until the frame state is RUNNING.
@(private = "file")
run_to_frame :: proc(t: ^testing.T, system: ^Machine) -> bool {
	for _ in 0 ..< 600_000 {
		state, _ := inspect_gfx2(system)
		if state.frame_state == 1 {
			return true
		}
		run_clocks(system, 1)
	}
	return testing.expect(t, false, "the frame never started")
}

@(test)
timeline_v1_refused :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	events: [4]Gfx_Timeline_Event
	_, written, ok := gfx_timeline(&system, .Active, 0, events[:])
	testing.expect(t, !ok)
	testing.expect_value(t, written, 0)
	testing.expect_value(t, events[0], Gfx_Timeline_Event{})
	_, _, ok = gfx_timeline_detail(&system, .Active, 0, 0, nil)
	testing.expect(t, !ok)
	builder: bytes.Buffer
	defer bytes.buffer_destroy(&builder)
	testing.expect(t, !gfx_timeline_csv(&system, .Active, bytes.buffer_to_stream(&builder)))
	testing.expect_value(t, bytes.buffer_length(&builder), 0)
}

@(test)
timeline_zero_set_odin :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system, config = V2_MIN_CONFIG)) {
		return
	}
	defer destroy(&system)
	events: [8]Gfx_Timeline_Event
	summary, written, ok := gfx_timeline(&system, .Active, 0, events[:])
	testing.expect(t, ok)
	testing.expect_value(t, summary.cost, 4161)
	testing.expect_value(t, summary.events, 4)
	testing.expect_value(t, written, 4)
	_, has := summary.cursor.?
	testing.expect(t, !has)
	testing.expect_value(t, events[1], Gfx_Timeline_Event{64, 1, 1, 0, 0, 0xffff_ffff, 0, 0})
	testing.expect_value(t, events[3].start, 4161)
}

@(test)
timeline_fill_fixture :: proc(t: ^testing.T) {
	system: Machine
	if !fill_machine(t, &system) {
		return
	}
	defer destroy(&system)
	if !run_to_frame(t, &system) {
		return
	}
	events: [8]Gfx_Timeline_Event
	summary, _, ok := gfx_timeline(&system, .Active, 0, events[:])
	state, _ := inspect_gfx2(&system)
	testing.expect(t, ok)
	testing.expect_value(t, summary.cost, 4262)
	testing.expect_value(t, summary.cost, state.frame_cost)
	testing.expect_value(t, summary.events, 5)
}

@(test)
timeline_cursor :: proc(t: ^testing.T) {
	system: Machine
	if !fill_machine(t, &system) {
		return
	}
	defer destroy(&system)
	if !run_to_frame(t, &system) {
		return
	}
	events: [8]Gfx_Timeline_Event
	run_clocks(&system, 100)
	summary, written, _ := gfx_timeline(&system, .Active, 0, events[:])
	state, _ := inspect_gfx2(&system)
	cursor, has := summary.cursor.?
	testing.expect(t, has)
	testing.expect_value(t, cursor, state.frame_cost - state.frame_remaining)
	index := gfx_timeline_event_at(events[:written], cursor)
	testing.expect(t, index >= 0)
	if index >= 0 {
		event := events[index]
		testing.expect(t, cursor >= event.start && cursor < event.start + event.duration)
	}
	run_clocks(&system, 1)
	next, _, _ := gfx_timeline(&system, .Active, 0, events[:])
	later, _ := next.cursor.?
	testing.expect_value(t, later, cursor + 1)
	for _ in 0 ..< 40 {
		run_clocks(&system, 256)
	}
	done, _, _ := gfx_timeline(&system, .Active, 0, events[:])
	_, has = done.cursor.?
	testing.expect(t, !has)
}

@(test)
timeline_snapshot_neutral :: proc(t: ^testing.T) {
	system: Machine
	if !fill_machine(t, &system) {
		return
	}
	defer destroy(&system)
	if !run_to_frame(t, &system) {
		return
	}
	before := make([]byte, snapshot_size(&system))
	after := make([]byte, snapshot_size(&system))
	defer delete(before)
	defer delete(after)
	testing.expect(t, save_snapshot(&system, before))
	events: [8]Gfx_Timeline_Event
	spans: [8]Gfx_Timeline_Span
	_, _, events_ok := gfx_timeline(&system, .Active, 0, events[:])
	testing.expect(t, events_ok)
	testing.expect(t, events[1].duration > 0)
	total, _, detail_ok := gfx_timeline_detail(&system, .Active, 1, 0, spans[:])
	testing.expect(t, detail_ok)
	testing.expect(t, total > 0)
	builder: bytes.Buffer
	defer bytes.buffer_destroy(&builder)
	stream := bytes.buffer_to_stream(&builder)
	testing.expect(t, gfx_timeline_csv(&system, .Active, stream))
	testing.expect(t, gfx_timeline_detail_csv(&system, .Active, 1, stream))
	testing.expect(t, save_snapshot(&system, after))
	testing.expect(t, bytes.equal(before, after))

	restored: Machine
	if !testing.expect(t, init(&restored, config = V2_MIN_CONFIG)) {
		return
	}
	defer destroy(&restored)
	testing.expect(t, restore_snapshot(&restored, before))
	again: [8]Gfx_Timeline_Event
	gfx_timeline(&restored, .Active, 0, again[:])
	testing.expect_value(t, again, events)
}

@(test)
timeline_csv :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system, config = V2_MIN_CONFIG)) {
		return
	}
	defer destroy(&system)
	builder: bytes.Buffer
	defer bytes.buffer_destroy(&builder)
	testing.expect(t, gfx_timeline_csv(&system, .Active, bytes.buffer_to_stream(&builder)))
	text := string(bytes.buffer_to_bytes(&builder))
	testing.expect_value(
		t,
		text,
		"event,start,duration,kind,index,opcode,header,band,bytes,spans\n" +
		"0,0,64,FRAME_BASE,,,,,0,0\n" +
		"1,64,1,COMMAND,0,END,00000000,,0,0\n" +
		"2,65,4096,MEM_LATENCY,,,,,0,0\n" +
		"3,4161,0,MEM_TRANSFER,,,,,0,0\n",
	)
}

@(test)
timeline_detail_fixture :: proc(t: ^testing.T) {
	system: Machine
	if !fill_machine(t, &system) {
		return
	}
	defer destroy(&system)
	if !run_to_frame(t, &system) {
		return
	}
	events: [8]Gfx_Timeline_Event
	_, written, _ := gfx_timeline(&system, .Active, 0, events[:])
	found := false
	for event, ordinal in events[:written] {
		if event.spans == 0 {
			continue
		}
		found = true
		spans: [4]Gfx_Timeline_Span
		total, got, ok := gfx_timeline_detail(&system, .Active, ordinal, 0, spans[:])
		testing.expect(t, ok)
		testing.expect_value(t, total, int(event.spans))
		testing.expect_value(t, got, min(total, 4))
		testing.expect_value(t, spans[0].start, 4 * event.start)
	}
	testing.expect(t, found)
}
