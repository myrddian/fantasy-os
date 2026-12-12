/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package main

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:mcp"
import "cons32:microcode"
import "cons32:native"
import "cons32:simulator/machine"

main :: proc() {
	options, message := parse_options(os.args[1:])
	if message != "" {
		report_usage(message)
	}
	ok := mcp.run_stdio(nil, options.attach) if options.attach != "" else run_machine(options)
	if !ok {
		os.exit(1)
	}
}

run_machine :: proc(options: Options) -> bool {
	system: machine.Machine
	if !machine.init(&system, ram_bytes = options.ram_bytes, config = options.config) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		return false
	}
	defer machine.destroy(&system)
	if !load_options(&system, options) {
		return false
	}
	ok := mcp.run_stdio(&system, "")
	return machine.close_disk_session(&system) && ok
}

load_program_file :: proc(system: ^machine.Machine, path: string) -> bool {
	file, err := os.open(path)
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
		return false
	}
	defer os.close(file)
	data, allocation_error := make([]byte, machine.NATIVE_IMAGE_CAPACITY + 1)
	if allocation_error != nil {
		fmt.eprintln("Could not allocate the program image buffer")
		return false
	}
	defer delete(data)
	count, read_error := os.read_full(file, data)
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return false
	}
	if _, version := native.unpack(data[:count]); version != 0 {
		if !machine.load_native(system, data[:count]) {
			fmt.eprintfln("%s: %s", path, machine.native_load_error(system, data[:count]))
			return false
		}
		return true
	}
	program, valid := microcode.read_image(data[:count])
	if !valid || !machine.load_program(system, &program) {
		fmt.eprintfln("%s: invalid CONS-32 microprogram image", path)
		return false
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
