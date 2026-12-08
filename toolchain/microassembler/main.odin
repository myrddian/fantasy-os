/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:fmt"
import "core:os"
import "cons32:microcode"

main :: proc() {
	if len(os.args) != 2 {
		fmt.eprintln("Usage: cons32-microasm SOURCE.uasm > PROGRAM.c32u")
		os.exit(2)
	}
	if !assemble_file(os.args[1]) {
		os.exit(1)
	}
}

assemble_file :: proc(path: string) -> bool {
	program, diagnostic := assemble_path(path)
	if diagnostic.message != "" {
		if diagnostic.line == 0 {
			fmt.eprintln(diagnostic.message)
		} else {
			fmt.eprintfln("%s:%d: %s", diagnostic.file, diagnostic.line, diagnostic.message)
		}
		return false
	}
	data := microcode.image_bytes(&program)
	if _, write_error := os.write(os.stdout, data[:]); write_error != nil {
		fmt.eprintfln("Could not write image: %s", os.error_string(write_error))
		return false
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
