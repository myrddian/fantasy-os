/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:strings"

@(private)
elf_arguments :: proc(path: string, args: json.Object, index: string) -> (Workbench_Run, string, []string, string) {
	if len(path) <= 5 {
		return {}, "", nil, "path must name an ELF file below /WORK"
	}
	view := "symbols"
	run := Workbench_Run{view = .ELF}
	for key, value in args {
		switch key {
		case "path", "offset":
		case "view":
			name, ok := value.(json.String)
			if !ok || (name != "sections" && name != "symbols" && name != "relocations") {
				return {}, "", nil, "view must be sections, symbols, or relocations"
			}
			view = name
		case "ifVersion":
			version, ok := unsigned_argument(value, 0, max(u32))
			if !ok {
				return {}, "", nil, "ifVersion must be a u32"
			}
			run.version = version
		case:
			return {}, "", nil, "Unexpected elf.inspect argument"
		}
	}
	arguments := make([]string, 5)
	copy(arguments, []string{view, "--from", index, "--records", path})
	return run, "/BIN/HEXDUMP", arguments, ""
}

Elf_Entry :: struct {
	index: u32,
	name: string,
	type: string,
	section: string `json:"section,omitempty"`,
	bind: string `json:"bind,omitempty"`,
	fileOffset: Maybe(u32) `json:"fileOffset,omitempty"`,
	size: Maybe(u32) `json:"size,omitempty"`,
	flags: Maybe(u32) `json:"flags,omitempty"`,
	alignment: Maybe(u32) `json:"alignment,omitempty"`,
	value: Maybe(u32) `json:"value,omitempty"`,
	offset: Maybe(u32) `json:"offset,omitempty"`,
	symbolIndex: Maybe(u32) `json:"symbolIndex,omitempty"`,
	addend: Maybe(u32) `json:"addend,omitempty"`,
	nameTruncated: bool,
}

@(private)
elf_fields :: proc(view: string, fields: []string) -> (entry: Elf_Entry, valid: bool) {
	if len(fields) < 7 {
		return {}, false
	}
	entry.index, valid = parse_workbench_word(fields[0])
	if !valid {
		return {}, false
	}
	switch view {
	case "sections":
		if len(fields) != 7 {
			return {}, false
		}
		entry.name, entry.type = fields[1], fields[2]
		return entry, elf_number(&entry.fileOffset, fields[3]) && elf_number(&entry.size, fields[4]) &&
		              elf_number(&entry.flags, fields[5]) && elf_number(&entry.alignment, fields[6])
	case "symbols", "relocations":
		if len(fields) != 8 || (fields[6] != "0" && fields[6] != "1") {
			return {}, false
		}
		entry.name, valid = unhex_workbench(fields[7])
		if !valid {
			return {}, false
		}
		entry.nameTruncated = fields[6] == "1"
		if view == "symbols" {
			entry.bind, entry.type, entry.section = fields[3], fields[4], fields[5]
			valid = elf_number(&entry.value, fields[1]) && elf_number(&entry.size, fields[2])
		} else {
			entry.section, entry.type = fields[1], fields[3]
			valid = elf_number(&entry.offset, fields[2]) && elf_number(&entry.symbolIndex, fields[4]) &&
			        elf_number(&entry.addend, fields[5])
		}
		return entry, valid
	}
	return {}, false
}

@(private)
elf_number :: proc(out: ^Maybe(u32), text: string) -> bool {
	number, ok := parse_workbench_word(text)
	if ok {
		out^ = number
	}
	return ok
}

@(private)
elf_result :: proc(call: Reply, run: Workbench_Run, lines: []string) -> bool {
	header := strings.split(lines[0], "\t", context.temp_allocator)
	if len(header) != 5 || header[0] != "ELF" ||
	   (header[1] != "sections" && header[1] != "symbols" && header[1] != "relocations") {
		return tool_error(call, "The guest returned an invalid ELF page")
	}
	version, version_ok := parse_workbench_word(header[2])
	total, total_ok := parse_workbench_word(header[3])
	next, next_ok := parse_workbench_word(header[4])
	if !version_ok || !total_ok || !next_ok || next > total {
		return tool_error(call, "The guest returned an invalid ELF page")
	}
	if expected, supplied := run.version.?; supplied && expected != version {
		return tool_error(call, fs_guest_error(-6))
	}
	entries := make([]Elf_Entry, len(lines) - 1)
	for line, i in lines[1:] {
		entry, ok := elf_fields(header[1], strings.split(line, "\t", context.temp_allocator))
		if !ok || entry.index >= total {
			return tool_error(call, "The guest returned an invalid ELF entry")
		}
		entries[i] = entry
	}
	return workbench_reply(call, "ELF inspection page", struct {
		view: string,
		version, total, nextOffset: u32,
		entries: []Elf_Entry,
	}{header[1], version, total, next, entries})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
