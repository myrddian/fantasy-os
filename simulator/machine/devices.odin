package machine

import "core:encoding/endian"
import "core:mem"
import cpu "cons32:simulator/bindings"

DISK_BYTES :: cpu.DISK_BYTES
// The 8 MiB medium of peripherals v6. Until FAT v3 images replace them, such images load
// zero-extended to the 32 MiB medium.
LEGACY_DISK_BYTES :: 16384 * 512
SAMPLE_RATE :: cpu.SAMPLE_RATE
SAMPLE_CAPACITY :: cpu.SAMPLE_CAPACITY
SAMPLE_CHANNELS :: cpu.SAMPLE_CHANNELS
SOUND_CHANNEL_COUNT :: 8
SOUND_VOICE_COUNT :: 8
SOUND_CHANNEL_BASE :: 0x100
SOUND_VOICE_BASE :: 0x400
SOUND_STRIDE :: 0x40

// Device register word indices in the canonical device payload.
MODE_INDEX :: 19
CURSOR_INDEX :: 20
CURSOR_STYLE_INDEX :: 21
IRQ_PENDING_INDEX :: 22
IRQ_ENABLE_INDEX :: 23

read_register :: proc(machine: ^Machine, index: int) -> u32 {
	offset := cpu.REGISTER_OFFSET + 4 * index
	value, _ := endian.get_u32(machine.devices[offset:offset + 4], .Little)
	return value
}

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

// Loads a whole medium, or an 8 MiB image followed by zeros, into a machine that has not run.
load_disk :: proc(machine: ^Machine, image: []byte) -> bool {
	if (len(image) != DISK_BYTES && len(image) != LEGACY_DISK_BYTES) || inspect(machine).clocks != 0 {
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
