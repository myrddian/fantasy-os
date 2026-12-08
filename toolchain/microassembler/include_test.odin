/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:os"
import "core:strings"
import "core:testing"
import "cons32:microcode"

INCLUDE_DIRECTORY :: "build/include-test"

@(private = "file")
write_source :: proc(t: ^testing.T, name, text: string) -> string {
	path := strings.concatenate({INCLUDE_DIRECTORY, "/", name}, context.temp_allocator)
	testing.expect(t, os.write_entire_file(path, transmute([]byte)text) == nil)
	return path
}

@(private = "file")
setup :: proc(t: ^testing.T) {
	_ = os.make_directory(INCLUDE_DIRECTORY)
	_ = os.make_directory(INCLUDE_DIRECTORY + "/sub")
}

// Included words land in place, labels cross files, and a nested include resolves relative to
// the file that names it.
@(test)
include_in_place :: proc(t: ^testing.T) {
	setup(t)
	write_source(t, "sub/leaf.uasm", "leaf: ADD A1 ONE -> A1 RET\n")
	write_source(t, "sub/middle.uasm", "    CALL leaf\n.include \"leaf.uasm\" ; nested\n")
	top := write_source(t, "top.uasm", "    PASS_M A0 ONE -> A1\n.include \"sub/middle.uasm\"\n.dispatch 3 leaf\n")
	program, diagnostic := assemble_path(top)
	testing.expect_value(t, diagnostic.message, "")
	expected, _ := assemble("PASS_M A0 ONE -> A1\nCALL leaf\nleaf: ADD A1 ONE -> A1 RET\n.dispatch 3 leaf")
	testing.expect(t, program == expected)
	testing.expect_value(t, program.dispatch[3], 2)
}

@(test)
include_errors_name_the_file :: proc(t: ^testing.T) {
	setup(t)
	write_source(t, "bad.uasm", "HALT\nFROB\n")
	top := write_source(t, "outer.uasm", "HALT\n.include \"bad.uasm\"\n")
	_, diagnostic := assemble_path(top)
	testing.expect_value(t, diagnostic.file, INCLUDE_DIRECTORY + "/bad.uasm")
	testing.expect_value(t, diagnostic.line, 2)
	testing.expect_value(t, diagnostic.message, "Unknown clause")

	write_source(t, "late.uasm", "JMP nowhere\n")
	late := write_source(t, "late-top.uasm", "HALT\n\n.include \"late.uasm\"\n")
	_, diagnostic = assemble_path(late)
	testing.expect_value(t, diagnostic.file, INCLUDE_DIRECTORY + "/late.uasm")
	testing.expect_value(t, diagnostic.line, 1)

	missing := write_source(t, "missing-top.uasm", "HALT\n.include \"absent.uasm\"\n")
	_, diagnostic = assemble_path(missing)
	testing.expect_value(t, diagnostic.file, missing)
	testing.expect_value(t, diagnostic.line, 2)

	malformed := write_source(t, "malformed.uasm", "HALT\n.include absent.uasm\n")
	_, diagnostic = assemble_path(malformed)
	testing.expect_value(t, diagnostic.line, 2)
	testing.expect_value(t, diagnostic.message, "Expected .include \"FILE\"")
}

@(test)
include_cycles :: proc(t: ^testing.T) {
	setup(t)
	write_source(t, "a.uasm", "HALT\n.include \"sub/b.uasm\"\n")
	write_source(t, "sub/b.uasm", ".include \"../a.uasm\"\n")
	self := write_source(t, "self.uasm", ".include \"self.uasm\"\n")
	_, diagnostic := assemble_path(INCLUDE_DIRECTORY + "/a.uasm")
	testing.expect_value(t, diagnostic.message, "Circular .include")
	testing.expect_value(t, diagnostic.file, INCLUDE_DIRECTORY + "/sub/b.uasm")
	testing.expect_value(t, diagnostic.line, 1)
	_, diagnostic = assemble_path(self)
	testing.expect_value(t, diagnostic.message, "Circular .include")

	// The same file may be included twice when the second inclusion is not nested in the first.
	write_source(t, "word.uasm", "PASS_M A0 ONE -> A1\n")
	twice := write_source(t, "twice.uasm", ".include \"word.uasm\"\n.include \"word.uasm\"\nHALT\n")
	program, twice_diagnostic := assemble_path(twice)
	testing.expect_value(t, twice_diagnostic.message, "")
	testing.expect_value(t, program.control[1], program.control[0])
	testing.expect_value(t, program.control[2], microcode.HALT_WORD)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
