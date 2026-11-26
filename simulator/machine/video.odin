package machine

import cpu "cons32:simulator/bindings"

SCREEN_WIDTH :: cpu.SCREEN_WIDTH
SCREEN_HEIGHT :: cpu.SCREEN_HEIGHT
RGB_BYTES :: 3 * SCREEN_WIDTH * SCREEN_HEIGHT
MAX_RGB_BYTES :: 3 * cpu.HIRES_WIDTH * cpu.HIRES_HEIGHT

RASTER_OFFSET :: 0x010

frame_size :: proc(machine: ^Machine) -> (width, height: int) {
	raster: u32
	_ = cpu.cons32_video_peek(&machine.devices[0], RASTER_OFFSET, &raster)
	if raster == 1 {
		return cpu.HIRES_WIDTH, cpu.HIRES_HEIGHT
	}
	return SCREEN_WIDTH, SCREEN_HEIGHT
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
