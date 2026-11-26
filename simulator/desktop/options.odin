package desktop

import "core:fmt"
import "core:os"
import "cons32:simulator/machine"

USAGE :: "Usage: cons32-desktop [--once] [--disk FILE [--disk-out FILE]] PROGRAM.c32n"

Options :: struct {
	program, disk, disk_out: string,
	once:                    bool,
}

// Reads the command line after the program name. --disk-out needs --disk and writes the medium on exit.
parse_options :: proc(args: []string) -> (options: Options, ok: bool) {
	for index := 0; index < len(args); index += 1 {
		switch args[index] {
		case "--once":
			if options.once {
				return {}, false
			}
			options.once = true
		case "--disk", "--disk-out":
			slot := &options.disk if args[index] == "--disk" else &options.disk_out
			index += 1
			if slot^ != "" || index == len(args) || args[index] == "" {
				return {}, false
			}
			slot^ = args[index]
		case:
			if options.program != "" || args[index] == "" {
				return {}, false
			}
			options.program = args[index]
		}
	}
	return options, options.program != "" && (options.disk_out == "" || options.disk != "")
}

// Loads the medium first, as the monitor does, and then the program.
load_options :: proc(system: ^machine.Machine, options: Options) -> bool {
	if options.disk != "" && !machine.load_disk_file(system, options.disk) {
		return false
	}
	return load_image(system, options.program)
}

report_usage :: proc() {
	fmt.eprintln(USAGE)
	os.exit(2)
}
