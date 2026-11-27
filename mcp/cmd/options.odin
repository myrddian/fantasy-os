package main

import "core:fmt"
import "core:os"
import "cons32:simulator/machine"

USAGE :: "Usage: cons32-mcp [PROGRAM.c32u | PROGRAM.c32n] [--disk FILE]\n" +
	"       cons32-mcp --attach SOCKET"

Options :: struct {
	program, disk, attach: string,
}

// Reads the command line after the program name. The disk is read-only here: it is loaded and never
// written back.
parse_options :: proc(args: []string) -> (options: Options, ok: bool) {
	if len(args) == 2 && args[0] == "--attach" && args[1] != "" {
		return {attach = args[1]}, true
	}
	for index := 0; index < len(args); index += 1 {
		switch {
		case args[index] == "--attach":
			return {}, false
		case args[index] == "--disk":
			index += 1
			if options.disk != "" || index == len(args) || args[index] == "" {
				return {}, false
			}
			options.disk = args[index]
		case options.program != "" || args[index] == "":
			return {}, false
		case:
			options.program = args[index]
		}
	}
	return options, true
}

// Loads the medium first, as the monitor does, and then the program.
load_options :: proc(system: ^machine.Machine, options: Options) -> bool {
	if options.disk != "" && !machine.load_disk_file(system, options.disk) {
		return false
	}
	return options.program == "" || load_program_file(system, options.program)
}

report_usage :: proc() {
	fmt.eprintln(USAGE)
	os.exit(2)
}
