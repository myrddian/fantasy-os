/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native_tool

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:native"

// Enough text to disassemble the largest image into individual raw slots and reassemble it.
MAX_SOURCE_BYTES :: 16 * native.MAX_CODE_BYTES_V6

main :: proc() {
	if len(os.args) != 3 || (os.args[1] != "asm" && os.args[1] != "disasm") {
		fmt.eprintln("Usage:")
		fmt.eprintln("  cons32-native asm SOURCE.s32 > PROGRAM.c32n")
		fmt.eprintln("  cons32-native disasm PROGRAM.c32n")
		os.exit(2)
	}
	if !process_file(os.args[1], os.args[2]) {
		os.exit(1)
	}
}

process_file :: proc(mode, path: string) -> bool {
	file, err := os.open(path)
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
		return false
	}
	defer os.close(file)

	max_input := MAX_SOURCE_BYTES if mode == "asm" else native.MAX_IMAGE_BYTES
	declared, size_error := os.file_size(file)
	if size_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(size_error))
		return false
	}
	if declared < 0 || declared > i64(max_input) {
		fmt.eprintfln("%s: input exceeds %d bytes", path, max_input)
		return false
	}
	input, allocation_error := make([]byte, int(declared) + 1)
	if allocation_error != nil {
		fmt.eprintln("Could not allocate the input buffer")
		return false
	}
	defer delete(input)

	count, read_error := os.read_full(file, input)
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return false
	}
	if count > int(declared) {
		fmt.eprintfln("%s: input grew while it was being read", path)
		return false
	}
	if mode == "disasm" {
		return disassemble_file(path, input[:count])
	}

	output, diagnostic := assemble(string(input[:count]), context.allocator)
	if diagnostic.message != "" {
		fmt.eprintfln("%s:%d: %s", path, diagnostic.line, diagnostic.message)
		return false
	}
	defer delete(output)
	return write_output(output)
}

disassemble_file :: proc(path: string, image: []byte) -> bool {
	code, version := native.unpack(image)
	if version != native.VERSION_V6 {
		fmt.eprintfln("%s: Invalid C32N v6 header", path)
		return false
	}
	if native.validate_v6(code) != .Valid {
		fmt.eprintfln("%s: Invalid C32N v6 image size", path)
		return false
	}
	directive: string = ".version 6\n"
	if !write_output(transmute([]byte)directive) {
		return false
	}

	pc := 0
	for pc < len(code) {
		buffer: [96]byte
		line, size := native.disassemble_v6(code, pc, 0, buffer[:])
		if line == "" {
			fmt.eprintfln("%s: Truncated native code at byte %08X", path, pc)
			return false
		}
		if !write_output(transmute([]byte)line) {
			return false
		}
		pc += size
	}
	return true
}

write_output :: proc(data: []byte) -> bool {
	if _, err := os.write(os.stdout, data); err != nil {
		fmt.eprintfln("Could not write output: %s", os.error_string(err))
		return false
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
