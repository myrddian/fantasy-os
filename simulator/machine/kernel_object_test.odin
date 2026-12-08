/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:strings"
import "core:testing"

// The kernel object's symbols (kernel_object.odin): an packed ELF v2 object built by hand, decoded,
// placed at __kernel_start of a v2 kernel built by hand and resolved before the exports.

@(private = "file")
TEXT_BYTES :: 0x2000
@(private = "file")
DATA_BYTES :: 0x100
// With 1 MiB of system heap the region is 2 MiB, from 00C00000 to the stack slots of 16 MiB.
@(private = "file")
BSS_BYTES :: 0x000FDF00
@(private = "file")
KERNEL_START :: 0x00C00000
@(private = "file")
RECORDS :: 0x00D00000 // past the object's BSS, as the system heap is

@(private = "file")
Test_Symbol :: struct {
	name:          string,
	kind, section: u32,
	value:         u32,
}

// The symbols of a small kernel: the section symbols, statics, globals, a literal, an import and
// a HolyC32 device. Six are kept.
@(private = "file")
TEST_SYMBOLS_TABLE := [?]Test_Symbol{
	{"", 0, 0, 0},
	{"", 3, 1, 0},
	{"", 3, 2, 0},
	{"", 3, 3, 0},
	{"__cc_entry", 2, 1, 0},
	{"__S12_idle", 2, 1, 0x100},
	{"Print", 2, 1, 0x400},
	{"__S40_tick", 2, 1, 0x800},
	{"__D7", 1, 2, 0x10},
	{"__S41_ready", 1, 2, 0x20},
	{"__S42_table", 1, 3, 0x40},
	{"__kernel_start", 0, 0, 0},
	{"__S9_SCREEN", 0, 0xFFF1, 0x00F00000},
}

// An packed ELF v2 object with TEXT_BYTES of code, DATA_BYTES of data, BSS_BYTES of BSS and symbols.
@(private = "file")
build_object :: proc(symbols: []Test_Symbol, machine_type: u16 = 0xC032,
                     text_bytes := TEXT_BYTES, leading_text: []byte = nil, text_relocs: []byte = nil) -> []byte {
	strtab := strings.builder_make(context.temp_allocator)
	strings.write_byte(&strtab, 0)
	symtab := make([dynamic]byte, context.temp_allocator)
	for symbol in symbols {
		entry: [16]byte
		name := 0 if symbol.name == "" else strings.builder_len(strtab)
		if symbol.name != "" {
			strings.write_string(&strtab, symbol.name)
			strings.write_byte(&strtab, 0)
		}
		endian.put_u32(entry[0:4], .Little, u32(name))
		endian.put_u32(entry[4:8], .Little, symbol.value)
		entry[12] = u8(symbol.kind)
		endian.put_u16(entry[14:16], .Little, u16(symbol.section))
		append(&symtab, ..entry[:])
	}
	shstrtab := "\x00.text\x00.data\x00.bss\x00.symtab\x00.strtab\x00.shstrtab\x00.rel.text\x00.rel.data\x00"
	names := [9]u32{0, 1, 7, 13, 18, 26, 34, 44, 54}
	types := [9]u32{0, 1, 1, 8, 2, 3, 3, 9, 9}
	sizes := [9]int{
		0, text_bytes, DATA_BYTES, BSS_BYTES, len(symtab), strings.builder_len(strtab), len(shstrtab),
		len(text_relocs), 0,
	}
	offsets: [9]int
	file := make([dynamic]byte, 52, context.temp_allocator)
	contents := [9][]byte{
		nil, leading_text, nil, nil, symtab[:], strtab.buf[:], transmute([]byte)shstrtab, text_relocs, nil,
	}
	for index in 1..<9 {
		offsets[index] = len(file)
		if index == 1 || index == 2 {
			resize(&file, len(file) + sizes[index])
			copy(file[offsets[index]:], contents[index])
		} else if index != 3 {
			append(&file, ..contents[index])
		}
		for len(file) % 4 != 0 {
			append(&file, 0)
		}
	}
	table := len(file)
	resize(&file, table + 9 * 40)
	for index in 0..<9 {
		header := file[table + 40 * index:][:40]
		endian.put_u32(header[0:4], .Little, names[index])
		endian.put_u32(header[4:8], .Little, types[index])
		endian.put_u32(header[16:20], .Little, u32(offsets[index]))
		endian.put_u32(header[20:24], .Little, u32(sizes[index]))
		if 1 <= index && index <= 3 {
			endian.put_u32(header[32:36], .Little, 2 if index == 1 else 4)
		}
	}
	copy(file[0:7], []byte{0x7F, 'E', 'L', 'F', 1, 1, 1})
	endian.put_u16(file[16:18], .Little, 1)
	endian.put_u16(file[18:20], .Little, machine_type)
	endian.put_u32(file[20:24], .Little, 1)
	endian.put_u32(file[32:36], .Little, u32(table))
	endian.put_u32(file[36:40], .Little, 6)
	endian.put_u16(file[46:48], .Little, 40)
	endian.put_u16(file[48:50], .Little, 9)
	endian.put_u16(file[50:52], .Little, 6)
	return file[:]
}

@(test)
kernel_object_keeps_named_functions_and_objects :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	object, ok := read_kernel_object(build_object(TEST_SYMBOLS_TABLE[:]))
	defer destroy_kernel_object(&object)
	if !testing.expect(t, ok) {
		return
	}
	testing.expect_value(t, object.sizes, [4]u32{0, TEXT_BYTES, DATA_BYTES, BSS_BYTES})
	expected := [?]Object_Symbol{
		{"__cc_entry", "__cc_entry", 1, 0},
		{"idle", "__S12_idle", 1, 0x100},
		{"Print", "Print", 1, 0x400},
		{"tick", "__S40_tick", 1, 0x800},
		{"ready", "__S41_ready", 2, 0x20},
		{"table", "__S42_table", 3, 0x40},
	}
	if testing.expect_value(t, len(object.symbols), len(expected)) {
		for symbol, index in object.symbols {
			testing.expect_value(t, symbol, expected[index])
		}
	}
}

@(test)
kernel_object_rejects_other_files :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	past := TEST_SYMBOLS_TABLE
	past[5].value = TEXT_BYTES + 4 // a symbol past the end of .text
	good := build_object(TEST_SYMBOLS_TABLE[:])
	unterminated := build_object(TEST_SYMBOLS_TABLE[:]) // .strtab's last name without its NUL
	table := int(endian.get_u32(unterminated[32:36], .Little) or_else 0)
	strtab := unterminated[table + 5 * 40:][:40]
	strtab_start := endian.get_u32(strtab[16:20], .Little) or_else 0
	strtab_end := strtab_start + (endian.get_u32(strtab[20:24], .Little) or_else 0)
	unterminated[strtab_end - 1] = 'x'
	files := [?][]byte{
		transmute([]byte)string("not an object\n"),
		good[:100],
		build_object(TEST_SYMBOLS_TABLE[:], machine_type = 3),
		build_object(past[:]),
		unterminated,
	}
	for file, index in files {
		object, ok := read_kernel_object(file)
		testing.expectf(t, !ok && len(object.symbols) == 0, "file %d accepted", index)
	}
}

// A v2 kernel at 00C00000 of 16 MiB, with Print exported and its records past the object's BSS.
@(private = "file")
put_object_kernel :: proc(t: ^testing.T, system: ^Machine) {
	put(t, system, KERNEL_INFO_ADDRESS, KERNEL_MAGIC, 2, RECORDS, RECORDS + 0x1000, 64, RECORDS + 0x2000, 1,
		1024, 2, 77, 0x00004000, KERNEL_START, 0x01000000, 0x00002000)
	put_name(t, system, RECORDS + 0x2000, "Print")
	put(t, system, RECORDS + 0x2000 + 24, 0x00002000, KERNEL_START + 0x400)
	for id in u32(0)..<64 {
		put(t, system, RECORDS + 0x1000 + 64 * id, id)
	}
}

@(test)
kernel_object_symbols_resolve_first :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_object_kernel(t, &system)
	ok: bool
	file := build_object(TEST_SYMBOLS_TABLE[:])
	system.kernel_object, ok = read_kernel_object(file, system.allocator)
	testing.expect(t, ok)
	view, error := read_kernel_view(&system)
	defer destroy_kernel_view(&view)
	if !testing.expect_value(t, error, Kernel_Error.None) {
		return
	}
	testing.expect_value(t, view.kernel_end, KERNEL_START + TEXT_BYTES + DATA_BYTES + BSS_BYTES)

	data := u32(KERNEL_START + TEXT_BYTES)
	Case :: struct {
		address: u32,
		place:   Symbol_Place,
	}
	cases := [?]Case{
		// A static, then an export at the same address as its object symbol, which keeps its
		// shim, and static data and BSS, all offset from the nearest symbol at or below.
		{KERNEL_START + 0x104, {"idle", 4, .Kernel, 0, KERNEL_START + 0x100, 0}},
		{KERNEL_START + 0x408, {"Print", 8, .Function, 0x00002000, KERNEL_START + 0x400, 0}},
		{KERNEL_START + 0x1FFC, {"tick", 0x17FC, .Kernel, 0, KERNEL_START + 0x800, 0}},
		{data + 0x24, {"ready", 4, .Kernel, 0, data + 0x20, 0}},
		{data + DATA_BYTES + 0x50, {"table", 0x10, .Kernel, 0, data + DATA_BYTES + 0x40, 0}},
	}
	for item in cases {
		place, found := resolve_address(view, item.address)
		testing.expectf(t, found && place == item.place, "%08x: %v %v", item.address, found, place)
	}
	// Past the BSS, in the system heap and the records, the exports apply as before.
	_, found := resolve_address(view, view.kernel_end)
	testing.expect(t, !found)

	// Names resolve as shown and as named in the object, after the exports.
	for name in ([?]string{"tick", "__S40_tick"}) {
		symbol, symbol_found := find_symbol(view, name)
		testing.expect(t, symbol_found && symbol == Kernel_Symbol{"tick", 0, KERNEL_START + 0x800})
	}
	print, print_found := find_symbol(view, "Print")
	testing.expect(t, print_found && print == Kernel_Symbol{"Print", 0x00002000, KERNEL_START + 0x400})
}

// An object whose size does not give the running kernel's region, and a v1 kernel, place nothing.
@(test)
kernel_object_of_another_kernel_places_nothing :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	object, ok := read_kernel_object(build_object(TEST_SYMBOLS_TABLE[:]))
	defer destroy_kernel_object(&object)
	testing.expect(t, ok)
	info := Kernel_Info{version = 2, pool_end = KERNEL_START, ram_size = 0x01000000}
	placed, end := place_kernel_object(object, info, nil)
	testing.expect(t, len(placed) == len(object.symbols) && end != 0)
	delete(placed)
	for other in ([?]Kernel_Info{
		{version = 2, pool_end = KERNEL_START + 0x1000, ram_size = 0x01000000},
		{version = 2, pool_end = KERNEL_START, ram_size = 0x02000000},
		{version = 1, pool_end = KERNEL_START, ram_size = 0x01000000},
	}) {
		none, none_end := place_kernel_object(object, other, nil)
		testing.expectf(t, none == nil && none_end == 0, "placed for %v", other)
	}
}

// An export that lands where no function of the object starts places nothing, as from an object
// left over from an older build of the kernel. An export implemented under another name, at
// another function's start, and one outside the kernel's sections, still place the object.
@(test)
kernel_object_checks_the_exports :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	object, ok := read_kernel_object(build_object(TEST_SYMBOLS_TABLE[:]))
	defer destroy_kernel_object(&object)
	testing.expect(t, ok)
	info := Kernel_Info{version = 2, pool_end = KERNEL_START, ram_size = 0x01000000}
	others := [?]Kernel_Symbol{{"exit", 0x00002000, KERNEL_START + 0x100}, {"far", 0x00002008, 0x00004000}}
	placed, _ := place_kernel_object(object, info, others[:])
	testing.expect(t, len(placed) == len(object.symbols))
	delete(placed)
	stale := [?]Kernel_Symbol{{"Print", 0x00002000, KERNEL_START + 0x404}}
	none, none_end := place_kernel_object(object, info, stale[:])
	testing.expect(t, none == nil && none_end == 0)
}

// The running kernel exports Print at 00C00400, and the object, from another build, has it at
// 00C00404: the debugger names addresses from the exports only and says so once.
@(test)
kernel_object_of_an_older_build_is_reported :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_object_kernel(t, &system)
	moved := TEST_SYMBOLS_TABLE
	moved[6].value = 0x404
	ok: bool
	system.kernel_object, ok = read_kernel_object(build_object(moved[:]), system.allocator)
	testing.expect(t, ok)
	for _ in 0..<2 {
		view, error := read_kernel_view(&system)
		testing.expect_value(t, error, Kernel_Error.None)
		testing.expect(t, view.kernel == nil && system.kernel_object.reported)
		place, found := resolve_address(view, KERNEL_START + 0x408)
		testing.expect(t, found && place == Symbol_Place{"Print", 8, .Function, 0x00002000, KERNEL_START + 0x400, 0})
		destroy_kernel_view(&view)
	}
}

@(test)
kernel_object_places_data_after_an_odd_halfword_count :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	file := build_object(TEST_SYMBOLS_TABLE[:], text_bytes = TEXT_BYTES - 2)
	object, ok := read_kernel_object(file)
	defer destroy_kernel_object(&object)
	if !testing.expect(t, ok) {
		return
	}
	info := Kernel_Info{version = KERNEL_VERSION, pool_end = KERNEL_START, ram_size = 0x01000000}
	symbols, end := place_kernel_object(object, info, nil)
	defer delete(symbols)
	if testing.expect_value(t, len(symbols), 6) {
		testing.expect_value(t, symbols[4].name, "ready")
		testing.expect_value(t, symbols[4].address, KERNEL_START + TEXT_BYTES + 0x20)
		testing.expect_value(t, end, RECORDS)
	}
	old := build_object(TEST_SYMBOLS_TABLE[:])
	endian.put_u32(old[36:40], .Little, 0)
	bad, accepted := read_kernel_object(old)
	defer destroy_kernel_object(&bad)
	testing.expect(t, !accepted)
}

@(test)
kernel_object_relocation_requires_a_complete_long_operand :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	prefix := [?]byte{0x43, 0, 0xFE, 1, 0, 0, 0, 0}
	rel := [?]byte{4, 0, 0, 0, 2, 1, 0, 0}
	file := build_object(TEST_SYMBOLS_TABLE[:], leading_text = prefix[:], text_relocs = rel[:])
	object, ok := read_kernel_object(file)
	defer destroy_kernel_object(&object)
	testing.expect(t, ok)

	rel[0] = 2 // in the header rather than its operand
	bad_field := build_object(TEST_SYMBOLS_TABLE[:], leading_text = prefix[:], text_relocs = rel[:])
	bad, accepted := read_kernel_object(bad_field)
	defer destroy_kernel_object(&bad)
	testing.expect(t, !accepted)

	prefix[0], prefix[1], rel[0] = 0x0F, 1, 4 // short JZ goes to the long operand
	bad_jump := build_object(TEST_SYMBOLS_TABLE[:], leading_text = prefix[:], text_relocs = rel[:])
	bad2, accepted2 := read_kernel_object(bad_jump)
	defer destroy_kernel_object(&bad2)
	testing.expect(t, !accepted2)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
