package desktop

import "cons32:simulator/machine"

USAGE :: "Usage: cons32-desktop [--once] [--vblanks N] [--frame FILE] [--debug] " +
	"[--listen SOCKET] [--disk FILE [--disk-out FILE]] PROGRAM.c32n"

Options :: struct {
	program, frame, disk, disk_out, listen: string,
	vblanks:                        u32,
	once:                           bool,
	debug:                          bool, // open the debugger at start, paused before the first instruction
}

parse_options :: proc(args: []string) -> (Options, bool) {
	options: Options
	index := 0
	for index < len(args) {
		arg := args[index]
		index += 1
		switch arg {
		case "--once":
			if options.once {
				return {}, false
			}
			options.once = true
		case "--debug":
			if options.debug {
				return {}, false
			}
			options.debug = true
		case "--vblanks":
			if options.vblanks != 0 || index == len(args) {
				return {}, false
			}
			count, ok := parse_vblanks(args[index])
			if !ok {
				return {}, false
			}
			options.vblanks = count
			index += 1
		case "--frame", "--disk", "--disk-out", "--listen":
			if index == len(args) || !set_file_option(&options, arg, args[index]) {
				return {}, false
			}
			index += 1
		case:
			if options.program != "" || arg == "" || arg[0] == '-' {
				return {}, false
			}
			options.program = arg
		}
	}
	// --once is a batch run and cannot offer interactive debugging or attach.
	return options, options.program != "" && (options.once || options.vblanks == 0) &&
	                (options.disk_out == "" || options.disk != "") &&
	                !(options.once && (options.debug || options.listen != ""))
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

set_file_option :: proc(options: ^Options, arg, path: string) -> bool {
	if path == "" || (arg == "--frame" && path[0] == '-') {
		return false
	}
	slot := &options.frame
	switch arg {
	case "--disk":
		slot = &options.disk
	case "--disk-out":
		slot = &options.disk_out
	case "--listen":
		slot = &options.listen
	}
	if slot^ != "" {
		return false
	}
	slot^ = path
	return true
}

load_options :: proc(system: ^machine.Machine, options: Options) -> bool {
	if options.disk != "" && !machine.load_disk_file(system, options.disk) {
		return false
	}
	return load_image(system, options.program)
}
