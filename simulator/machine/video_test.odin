package machine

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
	builder := Builder{version = 2}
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
	expect_video_store(t, 0xf0100000, 10821376, 3)
	expect_video_store(t, 0xf0000000, 0, 2)
}
