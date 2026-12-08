/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:os"
import "core:path/filepath"
import "core:strings"
import "cons32:microcode"

MAX_SOURCE_BYTES :: 64 * 1024
MAX_INCLUDE_DEPTH :: 16

// Reads and assembles the file at path. Included files are read relative to the file that
// names them.
assemble_path :: proc(path: string) -> (microcode.Program, Diagnostic) {
	source, message := read_source(path)
	if message != "" {
		return {}, {path, 0, message}
	}
	return assemble(source, path)
}

// Recognizes `.include "FILE"` alone on a line, optionally followed by a comment. It returns
// the quoted name, or "" with true for a malformed directive so the caller reports it.
include_name :: proc(raw_line: string) -> (string, bool) {
	text := raw_line
	if comment := strings.index_byte(text, ';'); comment >= 0 {
		text = text[:comment]
	}
	text = strings.trim_space(text)
	if !strings.has_prefix(text, ".include") {
		return "", false
	}
	rest := strings.trim_space(text[len(".include"):])
	if len(rest) < 3 || rest[0] != '"' || rest[len(rest) - 1] != '"' {
		return "", true
	}
	name := rest[1:len(rest) - 1]
	if strings.index_byte(name, '"') >= 0 {
		return "", true
	}
	return name, true
}

// Assembles the named file in place of the directive. Errors inside it carry its own path.
include_file :: proc(state: ^Assembly, name: string, file: string, line: int) -> Diagnostic {
	if name == "" {
		return {file, line, "Expected .include \"FILE\""}
	}
	joined, _ := filepath.join({filepath.dir(file), name})
	path, _ := filepath.clean(joined)
	for open_file in state.files {
		cleaned, _ := filepath.clean(open_file)
		if cleaned == path {
			return {file, line, "Circular .include"}
		}
	}
	if len(state.files) >= MAX_INCLUDE_DEPTH {
		return {file, line, ".include nesting exceeds 16 files"}
	}
	source, message := read_source(path)
	if message != "" {
		return {file, line, message}
	}
	return assemble_source(state, source, path)
}

read_source :: proc(path: string) -> (string, string) {
	data, error := os.read_entire_file(path, context.temp_allocator)
	if error != nil {
		return "", strings.concatenate({path, ": ", os.error_string(error)}, context.temp_allocator)
	}
	if len(data) > MAX_SOURCE_BYTES {
		return "", strings.concatenate({path, ": source exceeds 65536 bytes"}, context.temp_allocator)
	}
	return string(data), ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
