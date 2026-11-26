package machine

import "core:mem"
import cpu "cons32:simulator/bindings"

SCREEN_WIDTH :: cpu.SCREEN_WIDTH
SCREEN_HEIGHT :: cpu.SCREEN_HEIGHT
RGB_BYTES :: 3 * SCREEN_WIDTH * SCREEN_HEIGHT
DISK_BYTES :: cpu.DISK_BYTES
SAMPLE_RATE :: cpu.SAMPLE_RATE
SAMPLE_CAPACITY :: cpu.SAMPLE_CAPACITY
SAMPLE_CHANNELS :: cpu.SAMPLE_CHANNELS

push_input :: proc(machine: ^Machine, event: u32) -> bool {
	return cpu.cons32_input_push(&machine.devices[0], event) != 0
}

send_mail :: proc(machine: ^Machine, word: u32) -> bool {
	return cpu.cons32_mail_send(&machine.devices[0], word) != 0
}

receive_mail :: proc(machine: ^Machine) -> (u32, bool) {
	word: u32
	present := cpu.cons32_mail_receive(&machine.devices[0], &word) != 0
	return word, present
}

// Drains whole frames into the interleaved left/right buffer and returns the frame count.
read_audio :: proc(machine: ^Machine, frames: []i16) -> int {
	capacity := min(len(frames) / SAMPLE_CHANNELS, SAMPLE_CAPACITY)
	if capacity == 0 {
		return 0
	}
	return int(cpu.cons32_audio_read(&machine.devices[0], &frames[0], u32(capacity)))
}

sound_peek :: proc(machine: ^Machine, offset: u32) -> (value: u32, ok: bool) {
	ok = cpu.cons32_sound_peek(&machine.devices[0], offset, &value) != 0
	return
}

// Composes the presentation frame by MODE: the framebuffer, the text plane, or both.
frame_rgb :: proc(machine: ^Machine, pixels: []byte) -> bool {
	if len(pixels) != RGB_BYTES {
		return false
	}
	mode := read_register(machine, MODE_INDEX)
	if mode != 1 {
		draw_framebuffer(machine, pixels)
	}
	if mode == 1 || mode == 2 {
		draw_text(machine, pixels, mode == 1)
	}
	return true
}

draw_framebuffer :: proc(machine: ^Machine, pixels: []byte) {
	frame := machine.devices[:cpu.FRAME_BYTES]
	palette := machine.devices[cpu.PALETTE_OFFSET:][:1024]
	for index, offset in frame {
		color := int(index) * 4
		base := offset * 3
		pixels[base] = palette[color + 2]
		pixels[base + 1] = palette[color + 1]
		pixels[base + 2] = palette[color]
	}
}

load_disk :: proc(machine: ^Machine, image: []byte) -> bool {
	if len(image) > DISK_BYTES || len(image) % 512 != 0 || inspect(machine).clocks != 0 {
		return false
	}
	disk := machine.devices[cpu.DISK_OFFSET:][:DISK_BYTES]
	copy(disk, image)
	mem.zero_slice(disk[len(image):])
	return true
}

copy_disk :: proc(machine: ^Machine, output: []byte) -> bool {
	if len(output) != DISK_BYTES {
		return false
	}
	copy(output, machine.devices[cpu.DISK_OFFSET:][:DISK_BYTES])
	return true
}
