package desktop

import "cons32:simulator/machine"

USAGE :: "Usage: cons32-desktop [--once] [--vblanks N] [--frame FILE] PROGRAM.c32n"

Options :: struct {
	program, frame: string,
	vblanks:        u32,
	once:           bool,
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
		case "--frame":
			if options.frame != "" || index == len(args) || args[index] == "" || args[index][:1] == "-" {
				return {}, false
			}
			options.frame = args[index]
			index += 1
		case:
			if options.program != "" || arg == "" || arg[0] == '-' {
				return {}, false
			}
			options.program = arg
		}
	}
	return options, options.program != "" && (options.once || options.vblanks == 0)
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
