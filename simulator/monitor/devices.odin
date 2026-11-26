package monitor

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

load_disk_file :: proc(system: ^machine.Machine, path: string) -> bool {
	data, err := make([]byte, machine.DISK_BYTES + 1)
	if err != nil {
		fmt.eprintln("Could not allocate a disk image buffer")
		return false
	}
	defer delete(data)
	count, ok := read_file(path, data)
	if !ok {
		return false
	}
	if !machine.load_disk(system, data[:count]) {
		fmt.eprintfln("%s: expected a sector-aligned disk image of at most %d bytes",
			path, machine.DISK_BYTES)
		return false
	}
	return true
}

export_devices :: proc(system: ^machine.Machine, options: Options) -> bool {
	if options.frame != "" && !export_frame(system, options.frame) {
		return false
	}
	if options.text != "" && !export_text(system, options.text) {
		return false
	}
	if options.wav != "" && !export_audio(system, options.wav) {
		return false
	}
	if options.disk_out != "" {
		image, err := make([]byte, machine.DISK_BYTES)
		if err != nil {
			fmt.eprintln("Could not allocate a disk export buffer")
			return false
		}
		defer delete(image)
		return machine.copy_disk(system, image) && write_device_file(options.disk_out, image)
	}
	return true
}

export_frame :: proc(system: ^machine.Machine, path: string) -> bool {
	header := fmt.tprintf("P6\n%d %d\n255\n", machine.SCREEN_WIDTH, machine.SCREEN_HEIGHT)
	data, err := make([]byte, len(header) + machine.RGB_BYTES)
	if err != nil {
		fmt.eprintln("Could not allocate a frame export buffer")
		return false
	}
	defer delete(data)
	copy(data, header)
	return machine.frame_rgb(system, data[len(header):]) && write_device_file(path, data)
}

// Writes the 80 x 30 text grid as 30 UTF-8 lines through the CP437 table. Trailing blank cells
// are trimmed from every line, as in the MCP console_read tool.
export_text :: proc(system: ^machine.Machine, path: string) -> bool {
	builder: strings.Builder
	defer strings.builder_destroy(&builder)
	for y in 0 ..< cpu.TEXT_ROWS {
		row := machine.text_row(system, y)
		strings.write_string(&builder, row)
		strings.write_byte(&builder, '\n')
		delete(row)
	}
	return write_device_file(path, transmute([]byte)strings.to_string(builder))
}

export_audio :: proc(system: ^machine.Machine, path: string) -> bool {
	samples: [machine.SAMPLE_CAPACITY]i16
	data: [44 + machine.SAMPLE_CAPACITY * 2]byte
	count := machine.read_audio(system, samples[:])
	size := u32(2 * count)
	copy(data[:], string("RIFF"))
	endian.put_u32(data[4:8], .Little, 36 + size)
	copy(data[8:], string("WAVEfmt "))
	endian.put_u32(data[16:20], .Little, 16)
	endian.put_u16(data[20:22], .Little, 1)
	endian.put_u16(data[22:24], .Little, 1)
	endian.put_u32(data[24:28], .Little, machine.SAMPLE_RATE)
	endian.put_u32(data[28:32], .Little, machine.SAMPLE_RATE * 2)
	endian.put_u16(data[32:34], .Little, 2)
	endian.put_u16(data[34:36], .Little, 16)
	copy(data[36:], string("data"))
	endian.put_u32(data[40:44], .Little, size)
	for sample, index in samples[:count] {
		offset := 44 + 2 * index
		endian.put_u16(data[offset:offset + 2], .Little, u16(sample))
	}
	return write_device_file(path, data[:44 + size])
}

write_device_file :: proc(path: string, data: []byte) -> bool {
	err := write_snapshot(path, data)
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
		return false
	}
	return true
}
