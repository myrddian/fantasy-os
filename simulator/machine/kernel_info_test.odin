/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"

// Info block v2 (kernel_info.odin, spec/abi/kernel-v2.md#info-block): a kernel at the top of a
// 16 MiB RAM with its records in its BSS, built by hand. The layout comes from the block, and a
// v1 block at 003FFF00 is read only when 00001000 holds no magic.

@(private = "file")
V2_POOL_END :: 0x00C00000 // the kernel's first byte
@(private = "file")
V2_CRASH :: 0x00D00000
@(private = "file")
V2_TASKS :: 0x00D01000
@(private = "file")
V2_SYMBOLS :: 0x00D02000
@(private = "file")
V2_SHIMS :: 0x00002000

@(private = "file")
put_v2_task :: proc(t: ^testing.T, system: ^Machine, id, state: u32, name: string, pages, entry: u32) {
	address := V2_TASKS + 64 * id
	put(t, system, address, id, state, 1, 0, 0, 0, 0)
	put_name(t, system, address + 12, name)
	put(t, system, address + 28, pages, entry, 0, 1)
}

@(private = "file")
put_v2_symbol :: proc(t: ^testing.T, system: ^Machine, index: u32, name: string, target: u32) {
	address := V2_SYMBOLS + 32 * index
	put_name(t, system, address, name)
	put(t, system, address + 24, V2_SHIMS + 8 * index, target)
}

// Three symbols, Print and malloc in the kernel and Hook exported by SHELL in the pool, SHELL
// live and BADPTR crashed in the pool.
@(private = "file")
put_v2_kernel :: proc(t: ^testing.T, system: ^Machine) {
	put(t, system, KERNEL_INFO_ADDRESS, KERNEL_MAGIC, 2, V2_CRASH, V2_TASKS, 64, V2_SYMBOLS, 3, 1024, 2, 77,
		0x00004000, V2_POOL_END, 0x01000000, V2_SHIMS)
	put_v2_symbol(t, system, 0, "Print", 0x00C02000)
	put_v2_symbol(t, system, 1, "malloc", 0x00C03000)
	put_v2_symbol(t, system, 2, "Hook", 0x00005100)
	for id in u32(0)..<64 {
		put(t, system, V2_TASKS + 64 * id, id)
	}
	put_v2_task(t, system, 0, 2, "idle", 0, 0x00C01800)
	put_v2_task(t, system, 2, 1, "SHELL", 16, 0x00005000)
	put_v2_task(t, system, 3, 0, "BADPTR", 0, 0x00008000)
	put(t, system, V2_CRASH, 1, 3)
	put_name(t, system, V2_CRASH + 8, "BADPTR")
	put(t, system, V2_CRASH + 72, 1, 0x00008010)
}

@(test)
kernel_info_v2_gives_the_layout :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_v2_kernel(t, &system)
	// A v1 block left at 003FFF00 is ignored while 00001000 holds the magic.
	put(t, &system, KERNEL_INFO_ADDRESS_V1, KERNEL_MAGIC, 1)

	view, error := read_kernel_view(&system)
	defer destroy_kernel_view(&view)
	if !testing.expect_value(t, error, Kernel_Error.None) {
		return
	}
	testing.expect_value(t, view.info, Kernel_Info{2, V2_CRASH, V2_TASKS, 64, V2_SYMBOLS, 3, 1024, 2, 77,
		0x00004000, V2_POOL_END, 0x01000000, V2_SHIMS, 0, 0})
	testing.expect_value(t, pool_pages(view.info), 0x00BFC000 / 4096)

	Case :: struct {
		address: u32,
		place:   Symbol_Place,
	}
	cases := [?]Case{
		{0x00002004, {"Print", 4, .Shim, V2_SHIMS, 0x00C02000, 0}},
		{0x00C02010, {"Print", 0x10, .Function, V2_SHIMS, 0x00C02000, 0}},
		{0x00C03000, {"malloc", 0, .Function, V2_SHIMS + 8, 0x00C03000, 0}},
		{0x00005104, {"Hook", 4, .Function, V2_SHIMS + 16, 0x00005100, 0}},
		{0x00005010, {"SHELL", 0x10, .Program, 0, 0x00005000, 2}},
		{0x00008008, {"BADPTR", 8, .Program, 0, 0x00008000, 3}},
	}
	for item in cases {
		place, found := resolve_address(view, item.address)
		testing.expectf(t, found && place == item.place, "%08x: %v %v", item.address, found, place)
	}
	// The null page, the info block, the shim block past the used shims, the pool below the first
	// program, the kernel below its first export, its BSS and past RAM resolve to nothing.
	for address in ([?]u32{0, 0x00001000, 0x00002018, 0x00004000, 0x00C00000, V2_CRASH, 0x01000000}) {
		_, found := resolve_address(view, address)
		testing.expectf(t, !found, "%08x resolved", address)
	}
	crash, crash_found := resolve_crash_address(view, 0x00008010)
	testing.expect(t, crash_found && crash.name == "BADPTR" && crash.offset == 0x10)
}

@(test)
kernel_info_v2_rejects_a_bad_layout :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_v2_kernel(t, &system)

	Case :: struct {
		address, word: u32,
		error:         Kernel_Error,
	}
	cases := [?]Case{
		{KERNEL_INFO_ADDRESS + 4, 1, .Bad_Version},
		{KERNEL_INFO_ADDRESS + 4, 3, .Bad_Version},
		{KERNEL_INFO_ADDRESS + 40, 0x00004004, .Bad_Layout},
		{KERNEL_INFO_ADDRESS + 40, V2_POOL_END, .Bad_Layout},
		{KERNEL_INFO_ADDRESS + 44, 0x00C00800, .Bad_Layout},
		{KERNEL_INFO_ADDRESS + 44, 0x01001000, .Bad_Layout},
		{KERNEL_INFO_ADDRESS + 48, 0x02000000, .Bad_Layout},
		{KERNEL_INFO_ADDRESS + 52, 0x00002002, .Bad_Layout},
		{KERNEL_INFO_ADDRESS + 52, 0x00FFF000, .Bad_Layout},
		{V2_SYMBOLS + 32 + 24, V2_SHIMS, .Corrupt_Record},
		{V2_TASKS + 64 * 2 + 28, 0x00BFC000 / 4096 + 1, .Corrupt_Record},
	}
	for item in cases {
		before, _ := read_memory(&system, item.address, 1, 4)
		defer delete(before)
		put(t, &system, item.address, item.word)
		view, view_error := read_kernel_view(&system)
		testing.expectf(t, view_error == item.error, "%08x = %08x: %v", item.address, item.word, view_error)
		destroy_kernel_view(&view)
		put(t, &system, item.address, before[0])
	}

	// A heap of the whole pool is in range. Without the magic at 00001000 the v1 block is read,
	// and it is not there either.
	put(t, &system, V2_TASKS + 64 * 2 + 28, 0x00BFC000 / 4096)
	view, error := read_kernel_view(&system)
	destroy_kernel_view(&view)
	testing.expect_value(t, error, Kernel_Error.None)
	put(t, &system, KERNEL_INFO_ADDRESS, 0)
	_, missing := read_kernel_info(&system)
	testing.expect_value(t, missing, Kernel_Error.No_Kernel)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
