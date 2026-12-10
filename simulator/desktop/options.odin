/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:fmt"
import "core:os"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

USAGE :: "Usage: cons32-desktop [--once] [--vblanks N] [--frame FILE] [--debug] [--ram-mib N] " +
	machine.CONFIG_USAGE + " " +
	"[--listen SOCKET] [--disk FILE [--disk-out FILE | --disk-volatile]] [--symbols KERNEL.o] " +
	"[--hotspots FILE] PROGRAM.c32n"

Options :: struct {
	program, frame, disk, disk_out, symbols, listen, hotspots: string,
	vblanks, ram_bytes:                              u32,
	once, volatile_disk:                             bool,
	// Open the debugger at start, paused before the first instruction.
	debug:                                           bool,
	// The machine configuration (--graphics and the four V2 sizes); V1 unless asked.
	config:                                          machine.Machine_Config,
	// Set only on a refused parse: the message naming the bad configuration option.
	message:                                         string,
}

parse_options :: proc(args: []string) -> (Options, bool) {
	options := Options{ram_bytes = cpu.RAM_BYTES, config = machine.V1_CONFIG}
	config_parse: machine.Config_Parse
	explicit_ram := false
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
		case "--disk-volatile":
			if options.volatile_disk {
				return {}, false
			}
			options.volatile_disk = true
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
		case "--ram-mib":
			if explicit_ram || index == len(args) {
				return {}, false
			}
			value, ok := machine.parse_ram_mib(args[index])
			if !ok {
				return {}, false
			}
			options.ram_bytes = value
			explicit_ram = true
			index += 1
		case "--graphics", "--tram-input-kib", "--tram-map-kib", "--tram-output-kib", "--vram-mib":
			if message := config_argument(&config_parse, arg, args[index:]); message != "" {
				return Options{message = message}, false
			}
			index += 1
		case "--frame", "--disk", "--disk-out", "--symbols", "--listen", "--hotspots":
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
	config, message := machine.config_finish(config_parse)
	if message != "" {
		return Options{message = message}, false
	}
	options.config = config
	// --once is a batch run and cannot offer interactive debugging or attach.
	return options, options.program != "" && (options.once || options.vblanks == 0) &&
	                (options.disk != "" || options.disk_out == "" && !options.volatile_disk) &&
	                !(options.volatile_disk && options.disk_out != "") &&
	                !(options.once && (options.debug || options.listen != ""))
}

// Applies one --graphics or size option whose value, if any, opens rest. Returns "" or the
// message naming the bad option.
config_argument :: proc(parse: ^machine.Config_Parse, arg: string, rest: []string) -> string {
	if len(rest) == 0 {
		return fmt.tprintf("%s needs a value", arg)
	}
	return machine.config_option(parse, arg, rest[0])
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
	if path == "" || ((arg == "--frame" || arg == "--hotspots") && path[0] == '-') {
		return false
	}
	slot := &options.frame
	switch arg {
	case "--disk":
		slot = &options.disk
	case "--disk-out":
		slot = &options.disk_out
	case "--symbols":
		slot = &options.symbols
	case "--listen":
		slot = &options.listen
	case "--hotspots":
		slot = &options.hotspots
	}
	if slot^ != "" {
		return false
	}
	slot^ = path
	return true
}

// Loads the kernel object's symbols, the medium and then the image. A --symbols file that is not
// an ELF v1 object is a usage error.
load_options :: proc(system: ^machine.Machine, options: Options) -> bool {
	if options.symbols != "" {
		switch machine.load_kernel_object(system, options.symbols) {
		case .None:
		case .Unreadable:
			return false
		case .Invalid:
			fmt.eprintln(USAGE)
			os.exit(2)
		}
	}
	if options.disk != "" && !machine.mount_disk_file(system, options.disk, options.disk_out, options.volatile_disk) {
		return false
	}
	return load_image(system, options.program)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
