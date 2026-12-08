/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:strings"
import "cons32:native"

@(private)
ELF_HEADER_BYTES :: 52
@(private)
SECTION_COUNT :: 9
@(private)
SECTION_BYTES :: 40
@(private)
SYMBOL_BYTES :: 16
@(private)
SYMTAB :: 4
@(private)
STRTAB :: 5
@(private)
SHSTRTAB :: 6
// The section names and types of spec/abi/elf-v1.md#sections, by index.
@(private, rodata)
SECTION_NAMES := [SECTION_COUNT]string{"", ".text", ".data", ".bss", ".symtab", ".strtab", ".shstrtab",
	".rel.text", ".rel.data"}
@(private, rodata)
SECTION_TYPES := [SECTION_COUNT]u32{0, 1, 1, 8, 2, 3, 3, 9, 9}

@(private)
Section :: struct {
	offset, size: int,
}

// The nine sections of the packed ELF contract. Only .bss has no file bytes.
@(private)
read_sections :: proc(file: []byte) -> (sections: [SECTION_COUNT]Section, ok: bool) {
	ident := [?]byte{0x7F, 'E', 'L', 'F', 1, 1, 1}
	if len(file) < ELF_HEADER_BYTES || string(file[:7]) != string(ident[:]) || half(file, 16) != 1 ||
	   half(file, 18) != 0xC032 || word(file, 20) != 1 || word(file, 36) != 6 ||
	   half(file, 46) != SECTION_BYTES ||
	   half(file, 48) != SECTION_COUNT || half(file, 50) != SHSTRTAB {
		return {}, false
	}
	table := int(word(file, 32))
	if table % 4 != 0 || table < ELF_HEADER_BYTES || table > len(file) ||
	   len(file) - table < SECTION_COUNT * SECTION_BYTES {
		return {}, false
	}
	types: [SECTION_COUNT]u32
	names: [SECTION_COUNT]u32
	for &section, index in sections {
		header := file[table + index * SECTION_BYTES:][:SECTION_BYTES]
		names[index], types[index] = word(header, 0), word(header, 4)
		section = {int(word(header, 16)), int(word(header, 20))}
		if types[index] != SECTION_TYPES[index] ||
		   index != ELF_BSS && (section.offset % 4 != 0 || section.offset > len(file) ||
		                         len(file) - section.offset < section.size) {
			return {}, false
		}
		if ELF_TEXT <= index && index <= ELF_BSS {
			align := 2 if index == ELF_TEXT else 4
			if word(header, 32) != u32(align) || section.size % align != 0 {
				return {}, false
			}
		}
	}
	if !sections_disjoint(sections, table) {
		return {}, false
	}
	shstrtab := sections[SHSTRTAB]
	for index in 0..<SECTION_COUNT {
		name, named := name_at(file, shstrtab, names[index])
		if !named || name != SECTION_NAMES[index] {
			return {}, false
		}
	}
	symtab := sections[SYMTAB]
	return sections, symtab.size % SYMBOL_BYTES == 0 && symtab.size > 0 &&
	       sections[REL_TEXT].size % REL_BYTES == 0 && sections[REL_DATA].size % REL_BYTES == 0
}

@(private = "file")
REL_TEXT :: 7
@(private = "file")
REL_DATA :: 8
@(private = "file")
REL_BYTES :: 8

@(private = "file")
overlap :: proc(a, b: Section) -> bool {
	return a.size != 0 && b.size != 0 && a.offset < b.offset + b.size && b.offset < a.offset + a.size
}

@(private = "file")
sections_disjoint :: proc(sections: [SECTION_COUNT]Section, table: int) -> bool {
	for i in 1..<SECTION_COUNT {
		if i == ELF_BSS {
			continue
		}
		a := sections[i]
		if overlap(a, {0, ELF_HEADER_BYTES}) || overlap(a, {table, SECTION_COUNT * SECTION_BYTES}) {
			return false
		}
		for j in 1..<i {
			if j != ELF_BSS && overlap(a, sections[j]) {
				return false
			}
		}
	}
	return true
}

@(private)
section_data :: proc(file: []byte, section: Section) -> []byte {
	return file[section.offset:][:section.size]
}

@(private)
check_object_relocations :: proc(file: []byte, sections: [SECTION_COUNT]Section, starts: []bool) -> bool {
	text := section_data(file, sections[ELF_TEXT])
	syms := section_data(file, sections[SYMTAB])
	for table in REL_TEXT..=REL_DATA {
		rel := section_data(file, sections[table])
		target := sections[ELF_TEXT if table == REL_TEXT else ELF_DATA]
		previous: u32
		for i := 0; i < len(rel); i += REL_BYTES {
			offset, info := word(rel, i), word(rel, i + 4)
			symbol := int(info >> 8)
			if (i != 0 && offset <= previous) || symbol == 0 || symbol >= len(syms) / SYMBOL_BYTES ||
			   u64(offset) + 4 > u64(target.size) {
				return false
			}
			entry := syms[symbol * SYMBOL_BYTES:][:SYMBOL_BYTES]
			if !check_object_relocation(table, text, starts, offset, info & 0xff, entry) {
				return false
			}
			previous = offset
		}
	}
	return true
}

@(private = "file")
check_object_relocation :: proc(table: int, text: []byte, starts: []bool, offset, kind: u32,
                                symbol: []byte) -> bool {
	section := half(symbol, 14)
	if section == 0xfff1 {
		return false
	}
	if table == REL_DATA {
		return kind == 1 && offset % 4 == 0
	}
	op, valid := native.packed_text_operand(text, starts, offset)
	if kind != 2 || !valid {
		return false
	}
	if native.operand_kind(op) != .Address {
		return true
	}
	addend := word(text, int(offset))
	return addend % native.SLOT_BYTES == 0 &&
	       (section == 0 || section == ELF_TEXT && native.packed_text_start(starts, word(symbol, 4) + addend))
}

// The NUL-terminated name at offset in a string table, which must end inside the table.
@(private)
name_at :: proc(file: []byte, table: Section, offset: u32) -> (string, bool) {
	if int(offset) >= table.size {
		return "", false
	}
	bytes := file[table.offset + int(offset):table.offset + table.size]
	end := strings.index_byte(string(bytes), 0)
	if end < 0 {
		return "", false
	}
	return string(bytes[:end]), true
}

@(private)
word :: proc(bytes: []byte, offset: int) -> u32 {
	return endian.get_u32(bytes[offset:offset + 4], .Little) or_else 0
}

@(private)
half :: proc(bytes: []byte, offset: int) -> u32 {
	return u32(endian.get_u16(bytes[offset:offset + 2], .Little) or_else 0)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
