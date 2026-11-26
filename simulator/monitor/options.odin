package monitor

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:native"
import "cons32:simulator/machine"
import cpu "cons32:simulator/bindings"

Options :: struct {
	program, native_program, restore, save, rom: string,
	frame, wav, disk, disk_out, text:           string,
	clocks, max_clocks, vblanks:                u32,
	explicit_clocks, trace_micro:               bool,
}

parse_options :: proc(args: []string) -> (Options, string) {
	options := Options{clocks = machine.MAX_CLOCKS}
	index := 0
	for index < len(args) {
		arg := args[index]
		index += 1
		switch arg {
		case "--clocks":
			if options.explicit_clocks || index == len(args) {
				return {}, "Expected one clock budget"
			}
			value: u32
			for digit in args[index] {
				if digit < '0' || digit > '9' {
					return {}, "Invalid clock budget"
				}
				value = value * 10 + u32(digit - '0')
				if value > machine.MAX_CLOCKS {
					return {}, "Clock budget must be at most 4096"
				}
			}
			if value == 0 {
				return {}, "Clock budget must be positive"
			}
			options.clocks = value
			options.explicit_clocks = true
		case "--max-clocks":
			if options.max_clocks != 0 || index == len(args) {
				return {}, "Expected one maximum clock budget"
			}
			value: u64
			for digit in args[index] {
				if digit < '0' || digit > '9' {
					return {}, "Invalid maximum clock budget"
				}
				value = value * 10 + u64(digit - '0')
				if value > 4294967295 {
					return {}, "Maximum clock budget must be at most 4294967295"
				}
			}
			if value == 0 {
				return {}, "Maximum clock budget must be positive"
			}
			options.max_clocks = u32(value)
		case "--vblanks":
			if options.vblanks != 0 || index == len(args) {
				return {}, "Expected one vblank count"
			}
			value, ok := parse_vblanks(args[index])
			if !ok {
				return {}, "Vblank count must be an integer from 1 to 100000"
			}
			options.vblanks = value
		case "--trace-micro":
			options.trace_micro = true
			continue
		case "--rom", "--restore", "--save", "--native", "--frame", "--wav", "--disk", "--disk-out", "--text":
			if index == len(args) || args[index] == "" {
				return {}, "Expected a non-empty file path"
			}
			if !set_file_option(&options, arg, args[index]) {
				return {}, "Duplicate file option"
			}
		case:
			if arg == "" {
				return {}, "Image path must be non-empty"
			}
			if arg[0] == '-' || options.program != "" {
				return {}, "Unexpected monitor argument"
			}
			options.program = arg
			continue
		}
		index += 1
	}
	if options.max_clocks != 0 && options.explicit_clocks {
		return {}, "Use either --clocks or --max-clocks, not both"
	}
	if options.vblanks != 0 && (options.max_clocks != 0 || options.explicit_clocks) {
		return {}, "--vblanks cannot be combined with --clocks or --max-clocks"
	}
	if options.restore != "" &&
	   (options.program != "" || options.native_program != "" || options.rom != "" || options.disk != "") {
		return {}, "Restore supplies its own microprogram, ROM and disk"
	}
	if options.program != "" && options.native_program != "" {
		return {}, "Specify one microprogram or native image"
	}
	return options, ""
}

set_file_option :: proc(options: ^Options, arg, path: string) -> bool {
	slot := &options.rom
	switch arg {
	case "--restore":
		slot = &options.restore
	case "--save":
		slot = &options.save
	case "--native":
		slot = &options.native_program
	case "--frame":
		slot = &options.frame
	case "--wav":
		slot = &options.wav
	case "--disk":
		slot = &options.disk
	case "--disk-out":
		slot = &options.disk_out
	case "--text":
		slot = &options.text
	}
	if slot^ != "" {
		return false
	}
	slot^ = path
	return true
}

parse_vblanks :: proc(arg: string) -> (u32, bool) {
	value: u32
	for digit in arg {
		if digit < '0' || digit > '9' {
			return 0, false
		}
		value = value * 10 + u32(digit - '0')
		if value > machine.MAX_VBLANKS {
			return 0, false
		}
	}
	return value, value != 0
}

load_native_file :: proc(system: ^machine.Machine, path: string) -> bool {
	data, err := make([]byte, native.MAX_IMAGE_BYTES + 1)
	if err != nil {
		fmt.eprintln("Could not allocate a native image buffer")
		return false
	}
	defer delete(data)
	count, ok := read_file(path, data)
	if !ok {
		return false
	}
	if !machine.load_native(system, data[:count]) {
		fmt.eprintfln("%s: invalid CONS-32 native image", path)
		return false
	}
	return true
}

// The buffer includes one extra byte so growth or trailing bytes are rejected.
read_file :: proc(path: string, data: []byte) -> (int, bool) {
	file, open_error := os.open(path)
	if open_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(open_error))
		return 0, false
	}
	defer os.close(file)

	count, read_error := os.read_full(file, data)
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return 0, false
	}
	return count, true
}

load_rom_file :: proc(system: ^machine.Machine, path: string) -> bool {
	data: [cpu.ROM_BYTES + 1]byte
	count, ok := read_file(path, data[:])
	if !ok {
		return false
	}
	if !machine.load_rom(system, data[:count]) {
		fmt.eprintfln("%s: ROM exceeds %d bytes", path, cpu.ROM_BYTES)
		return false
	}
	return true
}

restore_file :: proc(system: ^machine.Machine, path: string) -> bool {
	data, err := make([]byte, machine.SNAPSHOT_SIZE + 1)
	if err != nil {
		fmt.eprintln("Could not allocate a snapshot read buffer")
		return false
	}
	defer delete(data)

	count, ok := read_file(path, data)
	if !ok {
		return false
	}
	if !machine.restore_snapshot(system, data[:count]) {
		fmt.eprintfln("%s: invalid CONS-32 snapshot", path)
		return false
	}
	return true
}

save_file :: proc(system: ^machine.Machine, path: string) -> bool {
	data, allocation_error := make([]byte, machine.SNAPSHOT_SIZE)
	if allocation_error != nil {
		fmt.eprintln("Could not allocate a snapshot write buffer")
		return false
	}
	defer delete(data)
	if !machine.save_snapshot(system, data) {
		return false
	}

	err := write_snapshot(path, data)
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
		return false
	}
	return true
}

write_snapshot :: proc(path: string, data: []byte) -> os.Error {
	file, err := os.create_temp_file(os.dir(path), ".cons32-snapshot-*")
	if err != nil {
		return err
	}
	temp := os.name(file)
	// Closing the file can invalidate its name, so keep a local copy.
	temp = fmt.tprintf("%s", temp)
	defer os.remove(temp)

	err = os.chmod(temp, {.Read_User, .Write_User})
	if err == nil {
		_, err = os.write(file, data)
	}
	if err == nil {
		err = os.sync(file)
	}
	close_error := os.close(file)
	if err == nil {
		err = close_error
	}
	if err != nil {
		return err
	}
	return os.rename(temp, path)
}
