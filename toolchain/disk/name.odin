/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"
import "core:strings"

NAME_MAX :: 40
NAME_PUNCTUATION :: "!#$%&'()-@^_{}~"
NAME_CHARACTERS :: "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789" + NAME_PUNCTUATION

// Name is a file name as text. A v1 name is uppercase 8.3 text such as "NAME.EXT". A v2 name is
// kept as written. Compare names with name_equal, which ignores ASCII case.
Name :: struct {
	text:   [NAME_MAX]byte,
	length: int,
}

make_name :: proc(text: string) -> Name {
	name := Name{length = len(text)}
	copy(name.text[:], text)
	return name
}

dot_name :: proc() -> Name {
	return make_name(".")
}

dot_dot_name :: proc() -> Name {
	return make_name("..")
}

name_string :: proc(name: Name) -> string {
	shown := name
	return strings.clone(string(shown.text[:shown.length]), context.temp_allocator)
}

fold :: proc(character: byte) -> byte {
	return character - 'a' + 'A' if character >= 'a' && character <= 'z' else character
}

name_equal :: proc(a, b: Name) -> bool {
	if a.length != b.length {
		return false
	}
	for index in 0 ..< a.length {
		if fold(a.text[index]) != fold(b.text[index]) {
			return false
		}
	}
	return true
}

is_dot_entry :: proc(name: Name) -> bool {
	return name_equal(name, dot_name()) || name_equal(name, dot_dot_name())
}

name_rule :: proc(version: int) -> string {
	if version == VERSION_1 {
		return fmt.tprintf("use an 8.3 name of ASCII letters, digits and %s", NAME_PUNCTUATION)
	}
	return "use 1 to 40 printable ASCII characters (space to ~) other than /"
}

parse_name :: proc(version: int, text: string) -> (name: Name, ok: bool) {
	for character in transmute([]byte)text {
		if character >= 0x80 {
			return {}, false
		}
	}
	if version == VERSION_1 {
		return parse_name_v1(text)
	}
	if len(text) < 1 || len(text) > NAME_MAX {
		return {}, false
	}
	for character in transmute([]byte)text {
		if character < 0x20 || character == '/' || character > 126 {
			return {}, false
		}
	}
	return make_name(text), true
}

parse_name_v1 :: proc(text: string) -> (name: Name, ok: bool) {
	base, dot, extension := strings.partition(text, ".")
	if len(base) < 1 || len(base) > 8 || len(extension) > 3 || (dot != "" && len(extension) == 0) {
		return {}, false
	}
	upper := strings.to_upper(text, context.temp_allocator)
	for character in transmute([]byte)upper {
		if character != '.' && strings.index_byte(NAME_CHARACTERS, character) < 0 {
			return {}, false
		}
	}
	if strings.count(text, ".") > 1 {
		return {}, false
	}
	return make_name(upper), true
}

// name_from_raw reads the name field of a directory entry.
name_from_raw :: proc(version: int, raw: []byte) -> Name {
	if version == VERSION_1 {
		base := strings.trim_right(string(raw[0:8]), " ")
		extension := strings.trim_right(string(raw[8:11]), " ")
		if extension == "" {
			return make_name(base)
		}
		return make_name(fmt.tprintf("%s.%s", base, extension))
	}
	length := 0
	for length < NAME_MAX && raw[length] != 0 {
		length += 1
	}
	return make_name(string(raw[:length]))
}

// name_to_raw writes the name field of a zeroed directory entry.
name_to_raw :: proc(version: int, name: Name, raw: []byte) {
	shown := name
	text := string(shown.text[:shown.length])
	if version != VERSION_1 {
		copy(raw[:NAME_MAX], text)
		return
	}
	for index in 0 ..< 11 {
		raw[index] = ' '
	}
	base, _, extension := strings.partition(text, ".")
	if strings.has_prefix(text, ".") {
		base, extension = text, ""
	}
	copy(raw[0:8], base)
	copy(raw[8:11], extension)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
