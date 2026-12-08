/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

@(private)
Video_Bus_Trace :: struct {
	edges: [2]Bus_Edge,
	count: int,
}

@(private)
trace_video_write :: proc(edge: Bus_Edge) {
	if edge.request.command == .Write {
		trace := cast(^Video_Bus_Trace)context.user_ptr
		if trace.count < len(trace.edges) {
			trace.edges[trace.count] = edge
		}
		trace.count += 1
	}
}

@(private)
expect_video_store :: proc(t: ^testing.T, address: u32, offset: int, edges: u64) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	builder := Builder{}
	lit(&builder, 7)
	lit(&builder, address)
	op(&builder, .STOREB, .HALT)
	image := finish(&builder)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}

	trace: Video_Bus_Trace
	context.user_ptr = &trace
	before_latch: u64
	for _ in 0..<100 {
		before := inspect(&system)
		event := clock_edge(&system, trace_video_write)
		after := inspect(&system)
		if after.bus.command == .Write {
			if before.bus.command == .Idle {
				before_latch = before.clocks
				testing.expect_value(t, after.bus.address, address)
				testing.expect_value(t, after.bus.lanes, u32(1))
			}
			testing.expect_value(t, system.devices[offset], byte(0))
		}
		if before.bus.command == .Write && after.bus.command == .Idle {
			testing.expect_value(t, event, cpu.Event.Retired)
			testing.expect_value(t, after.clocks - before_latch, edges)
			break
		}
		if event == .Idle || event == .Trapped {
			break
		}
	}

	if !testing.expect_value(t, trace.count, int(edges - 1)) {
		return
	}
	for index in 0..<trace.count {
		edge := trace.edges[index]
		testing.expect_value(t, edge.request.waited, u32(index))
		testing.expect_value(t, edge.ready, index == trace.count - 1)
		testing.expect_value(t, edge.failed, false)
	}
	testing.expect_value(t, system.devices[offset], byte(7))
}

@(test)
graphics_window_wait_edges :: proc(t: ^testing.T) {
	expect_video_store(t, 0xf0100000, 35987200, 3)
	expect_video_store(t, 0xf0000000, 0, 2)
}

@(private)
video_loop :: proc(system: ^Machine) -> bool {
	builder := Builder{}
	mark(&builder, "loop")
	branch(&builder, .JMP, "loop")
	image := finish(&builder)
	defer delete(image)
	return load_native(system, image)
}

@(private = "file")
submit_video_replay :: proc(t: ^testing.T, system: ^Machine) {
	devices := &system.devices[0]
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + 0x040, 1, 15), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + 0x080, 1, 15), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_video_bus(devices, .Write, 0xf0200000, 0x55555555, 15, 1), cpu.BUS_READY)
	for row in 0..<8 {
		reply := cpu.cons32_video_bus(devices, .Write, 0xf0200040 + u32(4 * row), 0x22222222, 15, 1)
		testing.expect_value(t, reply, cpu.BUS_READY)
	}
	// A 90-degree inverse transform with a distinct tile from BG0.
	sprite := [?]u32{0x00320064, 0x00040004, 2, 0x203, 0, 0xffff0000, 0x10000, 0, 0xfffcfffc, 0x00070007}
	for word, index in sprite {
		reply := cpu.cons32_video_bus(devices, .Write, 0xf0250000 + u32(4 * index), word, 15, 1)
		testing.expect_value(t, reply, cpu.BUS_READY)
	}
	// Row zero changes the backdrop to index 6, visible on the tiles' transparent rows.
	testing.expect_value(t, cpu.cons32_video_bus(devices, .Write, cpu.COPPER_BANK_BASE, 0x80000000, 15, 1), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_video_bus(devices, .Write, cpu.COPPER_BANK_BASE + 4, 6, 15, 1), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + 0x094, 1, 15), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + 0x004, 1, 15), cpu.BUS_READY)
}

@(private = "file")
replay_publish_edge :: proc(system: ^Machine) -> u64 {
	for _ in 0..<266_667 {
		event := clock_edge(system, nil)
		if event == .Idle || event == .Trapped {
			break
		}
		published, _ := video_peek(system, VIDEO_PUBLISHED_OFFSET)
		if published == 1 {
			return cpu.cons32_cpu_observe(system.cpu_state, .Clocks)
		}
	}
	return 0
}

@(private = "file")
reject_busy_render_without_countdown :: proc(t: ^testing.T, fork: ^Machine, snapshot: []byte) {
	remaining := SNAPSHOT_ROM_END + cpu.VIDEO_OFFSET + 4 * 24
	field := snapshot[remaining:][:4]
	saved_remaining, _ := endian.get_u32(field, .Little)
	endian.put_u32(field, .Little, 0)
	before := inspect(fork)
	testing.expect(t, !restore_snapshot(fork, snapshot), "Busy snapshots need a positive remaining count")
	testing.expect(t, inspect(fork) == before)
	endian.put_u32(field, .Little, saved_remaining)
}

@(test)
snapshot_busy_replay :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	if !testing.expect(t, video_loop(&system)) {
		return
	}
	_, _ = run_clocks(&system, 999)
	submit_video_replay(t, &system) // The following device tick is edge 1,000.
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	_, _ = run_clocks(&system, 1)
	testing.expect(t, save_snapshot(&system, snapshot))
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}
	mid, _ := run_clocks(&system, 300)
	mid_replay, _ := run_clocks(&fork, 300)
	testing.expect(t, mid == mid_replay)
	testing.expect_value(t, mid.state.clocks, 1_300)
	status, ok := video_peek(&system, VIDEO_STATUS_OFFSET)
	testing.expect(t, ok)
	testing.expect_value(t, status, 1)
	testing.expect(t, save_snapshot(&system, snapshot))

	reject_busy_render_without_countdown(t, &fork, snapshot)
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}

	publish_a := replay_publish_edge(&system)
	publish_b := replay_publish_edge(&fork)
	testing.expect_value(t, publish_a, 266_667)
	testing.expect_value(t, publish_b, publish_a)
	a, ok_a := run_vblanks(&system, 1)
	b, ok_b := run_vblanks(&fork, 1)
	testing.expect(t, ok_a && ok_b)
	testing.expect(t, a == b)
	testing.expect_value(t, a.clocks, 266_667)
	testing.expect_value(t, a.state.clocks, 533_334)
	rgb_a, rgb_b := make([]byte, RGB_BYTES), make([]byte, RGB_BYTES)
	defer delete(rgb_a)
	defer delete(rgb_b)
	testing.expect(t, frame_rgb(&system, rgb_a) && frame_rgb(&fork, rgb_b))
	testing.expect(t, string(rgb_a) == string(rgb_b))
	testing.expect_value(t, string(rgb_a[:3]), "\x00\x24\x55") // BG0 tile index 5.
	backdrop_pixel := 3 * (SCREEN_WIDTH + 8)
	testing.expect_value(t, string(rgb_a[backdrop_pixel:][:3]), "\x00\x24\xaa") // Copper backdrop index 6.
	sprite_pixel := 3 * (50 * SCREEN_WIDTH + 100)
	testing.expect_value(t, string(rgb_a[sprite_pixel:sprite_pixel + 3]), "\x24\x00\xaa")
	testing.expect(t, string(system.devices) == string(fork.devices))
}

@(test)
vblank_wrap_and_counts :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, video_loop(&system)) {
		return
	}

	// Restore a frame counter just before wrap and one edge before the blank.
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	accumulator := SNAPSHOT_ROM_END + cpu.VIDEO_OFFSET + 4 * 25
	endian.put_u32(snapshot[accumulator:accumulator + 4], .Little, 15_999_940)
	endian.put_u32(snapshot[accumulator + 4:accumulator + 8], .Little, max(u32))
	if !testing.expect(t, restore_snapshot(&system, snapshot)) {
		return
	}

	_, zero_ok := run_vblanks(&system, 0)
	_, large_ok := run_vblanks(&system, MAX_VBLANKS + 1)
	_, submit_readable := video_peek(&system, 0x004)
	testing.expect(t, !zero_ok && !large_ok && !submit_readable)
	testing.expect_value(t, inspect(&system).clocks, 0)

	result, ok := run_vblanks(&system, 1)
	frame, _ := video_peek(&system, VIDEO_FRAME_OFFSET)
	testing.expect(t, ok)
	testing.expect_value(t, result.clocks, 1)
	testing.expect_value(t, result.retired, 0)
	testing.expect_value(t, frame, 0)

	result, ok = run_vblanks(&system, 2)
	frame, _ = video_peek(&system, VIDEO_FRAME_OFFSET)
	testing.expect(t, ok)
	testing.expect_value(t, result.clocks, 533_334)
	testing.expect(t, result.retired > 0)
	testing.expect_value(t, frame, 2)
}

@(test)
vblank_stops_at_terminal_edge :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	halt, halt_ok := run_vblanks(&system, MAX_VBLANKS)
	testing.expect(t, halt_ok)
	testing.expect_value(t, halt.state.phase, cpu.Phase.Halted)
	testing.expect_value(t, halt.clocks, 9)
	testing.expect_value(t, halt.retired, 8)
	stopped, stopped_ok := run_vblanks(&system, 1)
	testing.expect(t, stopped_ok)
	testing.expect_value(t, stopped.clocks, 0)

	trap: Builder
	op(&trap, .DROP)
	load_packed(t, &system, &trap)
	fault, fault_ok := run_vblanks(&system, 1)
	testing.expect(t, fault_ok)
	testing.expect_value(t, fault.state.phase, cpu.Phase.Faulted)
	testing.expect_value(t, fault.state.fault, cpu.Fault.Micro_Trap)
	// The packed boot and reason-1 delivery stub stop on the terminal edge.
	testing.expect_value(t, fault.clocks, 50)
	testing.expect_value(t, fault.retired, 43)
	testing.expect_value(t, fault.clocks, fault.state.clocks)
	frame, _ := video_peek(&system, VIDEO_FRAME_OFFSET)
	testing.expect_value(t, frame, 0)
	stopped, stopped_ok = run_vblanks(&system, 1)
	testing.expect(t, stopped_ok)
	testing.expect_value(t, stopped.clocks, 0)
	testing.expect_value(t, stopped.state.clocks, fault.state.clocks)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
