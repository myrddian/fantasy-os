/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:fmt"
import "core:os"
import "core:strings"
import "cons32:native"

// The symbol table of the kernel's packed ELF v2 object (spec/abi/packed-native-v6.md), which a host loads with
// --symbols so that a debugger names the kernel's functions and objects that it does not export.
// ld keeps every symbol of the merged kernel in .symtab, local or not, so the object the boot
// stage carries, build/kernel.o, names them all.
//
// Only STT_FUNC and STT_OBJECT symbols of .text, .data and .bss are kept. That leaves out the
// section symbols, the imports, the absolute HolyC32 devices and the compiler's unnamed objects,
// the literals named __D<id>. A static is named __S<id>_name in the object, and is shown as name.

ELF_TEXT :: 1
ELF_DATA :: 2
ELF_BSS :: 3

@(private = "file")
STT_OBJECT :: 1
@(private = "file")
STT_FUNC :: 2

// A kept symbol: the name to show, the name in the object and where it lies in its section.
Object_Symbol :: struct {
	name, symbol:   string,
	section, value: u32,
}

// The kernel object's section sizes, indexed by section, and its kept symbols in table order.
// Strings and the slice belong to the allocator read_kernel_object was given. reported is set once
// read_kernel_view has said that the object is not the running kernel's.
Kernel_Object :: struct {
	sizes:    [ELF_BSS + 1]u32,
	symbols:  []Object_Symbol,
	reported: bool,
}

Object_Error :: enum {
	None,
	Unreadable, // the file could not be read
	Invalid, // the file is not a packed CONS-32 ELF object
}

// Reads the file at path into machine.kernel_object, replacing what was there. It prints its own
// error, which names the file.
load_kernel_object :: proc(machine: ^Machine, path: string) -> Object_Error {
	data, read_error := os.read_entire_file(path, machine.allocator)
	if read_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return .Unreadable
	}
	defer delete(data, machine.allocator)
	object, ok := read_kernel_object(data, machine.allocator)
	if !ok {
		fmt.eprintfln("%s: not a CONS-32 packed ELF v2 object", path)
		return .Invalid
	}
	destroy_kernel_object(&machine.kernel_object, machine.allocator)
	machine.kernel_object = object
	return .None
}

destroy_kernel_object :: proc(object: ^Kernel_Object, allocator := context.allocator) {
	for symbol in object.symbols {
		delete(symbol.name, allocator)
		delete(symbol.symbol, allocator)
	}
	delete(object.symbols, allocator)
	object^ = {}
}

// Decodes a packed ELF v2 object's sections and symbols, checking the header, the nine sections by
// name and type, that every table and name lies in the file and that every symbol of .text,
// .data or .bss lies in its section.
read_kernel_object :: proc(file: []byte, allocator := context.allocator) -> (Kernel_Object, bool) {
	sections, ok := read_sections(file)
	if !ok {
		return {}, false
	}
	text := section_data(file, sections[ELF_TEXT])
	starts, valid := native.packed_text_starts(text)
	if !valid || !check_object_relocations(file, sections, starts) {
		return {}, false
	}
	object: Kernel_Object
	for section in ELF_TEXT..=ELF_BSS {
		object.sizes[section] = u32(sections[section].size)
	}
	count := sections[SYMTAB].size / SYMBOL_BYTES
	symbols := make([dynamic]Object_Symbol, 0, count, allocator)
	for index in 0..<count {
		entry := file[sections[SYMTAB].offset + index * SYMBOL_BYTES:][:SYMBOL_BYTES]
		name, named := name_at(file, sections[STRTAB], word(entry, 0))
		value, section := word(entry, 4), half(entry, 14)
		in_section := section >= ELF_TEXT && section <= ELF_BSS
		kind := entry[12] & 0xF
		if !named || in_section && value > object.sizes[section] ||
		   section == ELF_TEXT && kind == STT_FUNC && !native.packed_text_start(starts, value) {
			ok = false
			break
		}
		named_object := name != "" && !strings.has_prefix(name, "__D")
		if in_section && (kind == STT_FUNC || kind == STT_OBJECT) && named_object {
			shown := shown_name(name, allocator)
			append(&symbols, Object_Symbol{shown, sanitized(name, allocator), section, value})
		}
	}
	object.symbols = symbols[:]
	if !ok {
		destroy_kernel_object(&object, allocator)
		return {}, false
	}
	return object, true
}

// A kept symbol at its address in the running kernel, sharing the object's names.
Placed_Symbol :: struct {
	name, symbol: string,
	address, section, relative: u32,
}

@(private = "file")
SYSTEM_HEAP_BYTES :: 0x00100000

// The kernel object's symbols at their addresses in the running kernel, and the end of its BSS.
// The boot stage (boot/stage.c, by kernel/reloc.c's rules) puts .text at __kernel_start, which
// info block v2 gives as the pool's end, aligned .data and then .bss. There are none
// when no object is loaded, when the info block is v1, when the kernel's region, from
// __kernel_start to the stack slots, is not the size the object gives, or when an export of the
// running kernel, one of exports, lies in the object's sections at an address where no function of
// the object starts: the object is then not the running kernel's. The slice is allocated with
// context.allocator.
place_kernel_object :: proc(
	object: Kernel_Object,
	info: Kernel_Info,
	exports: []Kernel_Symbol,
) -> (
	symbols: []Placed_Symbol,
	end: u32,
) {
	bases, limit := kernel_object_layout(object, info, exports)
	if limit == 0 {
		return nil, 0
	}
	symbols = make([]Placed_Symbol, len(object.symbols))
	for symbol, index in object.symbols {
		symbols[index] = {symbol.name, symbol.symbol, bases[symbol.section] + symbol.value, symbol.section, symbol.value}
	}
	return symbols, limit
}

// Checks the layout without allocating a second copy of the object's symbols.
@(private)
kernel_object_layout :: proc(object: Kernel_Object, info: Kernel_Info, exports: []Kernel_Symbol) -> (
	bases: [ELF_BSS + 1]u32, end: u32,
) {
	if len(object.symbols) == 0 || info.version != KERNEL_VERSION {
		return {}, 0
	}
	text_span := round_up(u64(object.sizes[ELF_TEXT]), 4)
	image := text_span + u64(object.sizes[ELF_DATA]) + u64(object.sizes[ELF_BSS])
	region := round_up(round_up(image, 8) + SYSTEM_HEAP_BYTES, 4096)
	if u64(info.pool_end) + region + native.V4_STACK_BYTES != u64(info.ram_size) {
		return {}, 0
	}
	bases = {0, info.pool_end, 0, 0}
	bases[ELF_DATA] = bases[ELF_TEXT] + u32(text_span)
	bases[ELF_BSS] = bases[ELF_DATA] + object.sizes[ELF_DATA]
	end = bases[ELF_BSS] + object.sizes[ELF_BSS]
	for export in exports {
		if export.target >= info.pool_end && export.target < end && !starts_function(object, bases, export.target) {
			return {}, 0
		}
	}
	return bases, end
}

// Whether a function of the object starts at address once placed at bases. An export is checked
// against every function, not only the one of its name: the console exports, Print among
// them, are implemented by kernel functions of other names, and the object also holds the
// runtime's own functions of the exported names. A stale object fails anyway, because a rebuild
// that moves code moves the exports off the starts of the old object's functions.
@(private = "file")
starts_function :: proc(object: Kernel_Object, bases: [ELF_BSS + 1]u32, address: u32) -> bool {
	for symbol in object.symbols {
		if symbol.section == ELF_TEXT && bases[ELF_TEXT] + symbol.value == address {
			return true
		}
	}
	return false
}

@(private = "file")
round_up :: proc(value, unit: u64) -> u64 {
	return (value + unit - 1) / unit * unit
}

// The name a static is shown by: __S<id>_name becomes name. Other names are shown as they are.
@(private = "file")
shown_name :: proc(name: string, allocator := context.allocator) -> string {
	if strings.has_prefix(name, "__S") {
		digits := 3
		for digits < len(name) && name[digits] >= '0' && name[digits] <= '9' {
			digits += 1
		}
		if digits > 3 && digits + 1 < len(name) && name[digits] == '_' {
			return sanitized(name[digits + 1:], allocator)
		}
	}
	return sanitized(name, allocator)
}

// A copy of name in which a byte outside printable ASCII, a quote or a backslash is '?', as the
// kernel's own names are shown (kernel_view.odin), so a name never needs escaping in a reply.
@(private = "file")
sanitized :: proc(name: string, allocator := context.allocator) -> string {
	bytes := make([]byte, len(name), allocator)
	for character, index in transmute([]byte)name {
		printable := character >= ' ' && character <= '~' && character != '"' && character != '\\'
		bytes[index] = character if printable else '?'
	}
	return string(bytes)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
