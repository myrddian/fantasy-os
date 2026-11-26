package monitor

import "core:fmt"
import "core:os"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/hostfile"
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

export_devices :: proc(system: ^machine.Machine, options: Options, audio: []byte) -> bool {
	if options.frame != "" && !export_frame(system, options.frame) {
		return false
	}
	if options.text != "" && !export_text(system, options.text) {
		return false
	}
	if options.wav != "" && !export_audio(options.wav, audio) {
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
	width, height := machine.frame_size(system)
	header := fmt.tprintf("P6\n%d %d\n255\n", width, height)
	data, err := make([]byte, len(header) + 3 * width * height)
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

write_device_file :: proc(path: string, data: []byte) -> bool {
	err := hostfile.write_replace(path, data)
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
		return false
	}
	return true
}
