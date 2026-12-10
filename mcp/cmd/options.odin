/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package main

import "core:fmt"
import "core:os"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

USAGE :: "Usage: cons32-mcp [PROGRAM.c32u | PROGRAM.c32n] [--disk FILE [--disk-out FILE | --disk-volatile]]\n" +
	"                   [--ram-mib N] [--symbols KERNEL.o]\n" +
	"                   " + machine.CONFIG_USAGE + "\n" +
	"       cons32-mcp --attach SOCKET"

Options :: struct {
	program, disk, disk_out, symbols, attach: string,
	ram_bytes:                                u32,
	config:                                   machine.Machine_Config,
	volatile_disk:                            bool,
}

// --disk-out chooses a separate destination for the mounted disk session.
// --attach takes no other option: the desktop owns the machine and its medium.
// On failure message names the problem and the caller prints it before the usage.
parse_options :: proc(args: []string) -> (options: Options, message: string) {
	if len(args) == 2 && args[0] == "--attach" && args[1] != "" {
		return {attach = args[1]}, ""
	}
	options.ram_bytes = cpu.RAM_BYTES
	explicit_ram := false
	config_parse: machine.Config_Parse
	for index := 0; index < len(args); index += 1 {
		switch {
		case args[index] == "--attach":
			return {}, "--attach takes no other option"
		case args[index] == "--disk-volatile":
			if options.volatile_disk {
				return {}, "--disk-volatile may be given only once"
			}
			options.volatile_disk = true
		case machine.config_option_name(args[index]):
			if index + 1 == len(args) {
				return {}, fmt.tprintf("%s needs a value", args[index])
			}
			if message := machine.config_option(&config_parse, args[index], args[index + 1]); message != "" {
				return {}, message
			}
			index += 1
		case args[index] == "--ram-mib":
			index += 1
			if explicit_ram || index == len(args) {
				return {}, "--ram-mib needs one value and may be given only once"
			}
			ram_bytes, ram_ok := machine.parse_ram_mib(args[index])
			if !ram_ok {
				return {}, "--ram-mib is not a valid size"
			}
			options.ram_bytes = ram_bytes
			explicit_ram = true
		case args[index] == "--disk" || args[index] == "--disk-out" || args[index] == "--symbols":
			slot := &options.disk
			if args[index] == "--disk-out" {
				slot = &options.disk_out
			} else if args[index] == "--symbols" {
				slot = &options.symbols
			}
			index += 1
			if slot^ != "" || index == len(args) || args[index] == "" {
				return {}, fmt.tprintf("%s needs one non-empty value and may be given only once", args[index - 1])
			}
			slot^ = args[index]
		case options.program != "" || args[index] == "":
			return {}, "Expected at most one non-empty program path"
		case:
			options.program = args[index]
		}
	}
	config, finish_message := machine.config_finish(config_parse)
	if finish_message != "" {
		return {}, finish_message
	}
	options.config = config
	if options.disk == "" && (options.disk_out != "" || options.volatile_disk) {
		return {}, "--disk-out and --disk-volatile need --disk"
	}
	if options.volatile_disk && options.disk_out != "" {
		return {}, "--disk-volatile and --disk-out exclude each other"
	}
	return options, ""
}

// Loads the kernel object's symbols, then the medium before the program, as the monitor does.
// A --symbols file that is not an ELF v1 object is a usage error.
load_options :: proc(system: ^machine.Machine, options: Options) -> bool {
	if options.symbols != "" {
		switch machine.load_kernel_object(system, options.symbols) {
		case .None:
		case .Unreadable:
			return false
		case .Invalid:
			report_usage()
		}
	}
	if options.disk != "" && !machine.mount_disk_file(system, options.disk, options.disk_out, options.volatile_disk) {
		return false
	}
	return options.program == "" || load_program_file(system, options.program)
}

report_usage :: proc(message := "") {
	if message != "" {
		fmt.eprintln(message)
	}
	fmt.eprintln(USAGE)
	os.exit(2)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
