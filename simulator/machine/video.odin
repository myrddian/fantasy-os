package machine

import cpu "cons32:simulator/bindings"

SCREEN_WIDTH :: cpu.SCREEN_WIDTH
SCREEN_HEIGHT :: cpu.SCREEN_HEIGHT
RGB_BYTES :: 3 * SCREEN_WIDTH * SCREEN_HEIGHT
MAX_RGB_BYTES :: 3 * cpu.HIRES_WIDTH * cpu.HIRES_HEIGHT

VIDEO_STATUS_OFFSET :: 0x000
VIDEO_FRAME_OFFSET :: 0x008
VIDEO_PUBLISHED_OFFSET :: 0x00c
RASTER_OFFSET :: 0x010
VIDEO_SPRITE_RESULT_OFFSET :: 0x01c
VIDEO_SPRITE_SAMPLES_OFFSET :: 0x020
VIDEO_RENDER_EDGES_OFFSET :: 0x024
MAX_VBLANKS :: 100_000

video_peek :: proc(machine: ^Machine, offset: u32) -> (value: u32, ok: bool) {
	ok = cpu.cons32_video_peek(&machine.devices[0], offset, &value) != 0
	return
}

frame_size :: proc(machine: ^Machine) -> (width, height: int) {
	raster, _ := video_peek(machine, RASTER_OFFSET)
	if raster == 1 {
		return cpu.HIRES_WIDTH, cpu.HIRES_HEIGHT
	}
	return SCREEN_WIDTH, SCREEN_HEIGHT
}

clocks_to_vblank :: proc(machine: ^Machine) -> u32 {
	return u32(cpu.cons32_machine_vblank_clocks(&machine.devices[0], 1))
}

// Fills the active frame prefix and returns false if pixels is too small.
frame_rgb :: proc(machine: ^Machine, pixels: []byte) -> bool {
	if len(pixels) == 0 {
		return false
	}
	capacity := u32(min(len(pixels), MAX_RGB_BYTES))
	width, height: u32
	return cpu.cons32_video_compose(&machine.devices[0], &pixels[0], capacity, &width, &height) != 0
}

// Returns false for an invalid count or exhausted guard. Halt and fault are reported in state.
run_vblanks :: proc(machine: ^Machine, count: u32) -> (Run_Result, bool) {
	if count == 0 || count > MAX_VBLANKS {
		return {}, false
	}
	if !machine.profile.active {
		return batch_vblanks(machine, count)
	}

	result: Run_Result
	start, _ := video_peek(machine, VIDEO_FRAME_OFFSET)
	target := start + count // FRAME and its target wrap modulo 2^32.
	limit := u64(count) * 266_667 + 4096
	phase := cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
	reached := false
	for result.clocks < limit && phase != .Halted && phase != .Faulted {
		event := clock_edge(machine, nil)
		if event == .Idle {
			break
		}
		result.clocks += 1
		// HALT retires. A fault returns Trapped and ends the loop before the final inspect.
		if event == .Retired {
			result.retired += 1
			phase = cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
		}
		frame, _ := video_peek(machine, VIDEO_FRAME_OFFSET)
		reached = frame == target
		if reached || event == .Trapped {
			break
		}
	}
	result.state = inspect(machine)
	return result, reached || result.state.phase == .Halted || result.state.phase == .Faulted
}

@(private)
batch_vblanks :: proc(machine: ^Machine, count: u32) -> (Run_Result, bool) {
	result: Run_Result
	start, _ := video_peek(machine, VIDEO_FRAME_OFFSET)
	phase := cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
	if phase != .Halted && phase != .Faulted {
		left := cpu.cons32_machine_vblank_clocks(&machine.devices[0], count)
		for left != 0 {
			limit := u32(min(left, u64(max(u32))))
			clocks, retired, _ := batch_edges(machine, limit, true)
			result.clocks += u64(clocks)
			result.retired += u64(retired)
			left -= u64(clocks)
			phase = cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
			if clocks < limit || phase == .Halted || phase == .Faulted {
				break
			}
		}
	}
	result.state = inspect(machine)
	frame, _ := video_peek(machine, VIDEO_FRAME_OFFSET)
	return result, frame == start + count || phase == .Halted || phase == .Faulted
}
