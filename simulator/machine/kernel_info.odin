/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

// The kernel info block (spec/abi/kernel-v2.md#info-block), where a debugger finds the kernel's
// records and its memory layout. Info block v2 is at 00001000, the one fixed address a host tool
// uses. A kernel of interface v1, as in an older snapshot, has its block at 003FFF00 and the fixed
// map of spec/abi/kernel-v1.md, which is tried when 00001000 holds no magic. Every address and
// count the block gives is checked before it is used.

KERNEL_INFO_ADDRESS :: 0x00001000
KERNEL_INFO_ADDRESS_V1 :: 0x003FFF00
KERNEL_MAGIC :: 0x4B323343 // the bytes "C32K"
KERNEL_VERSION :: 2
KERNEL_TASKS :: 64
CRASH_BACKTRACE :: 13

// The fixed map of kernel interface v1: the shim block starts the code area, and the pool follows.
V1_SHIM_BLOCK :: 0x00400000
V1_POOL_START :: 0x00800000
V1_POOL_END :: 0x00C00000

@(private = "file")
INFO_WORDS :: 19
@(private = "file")
V1_INFO_WORDS :: 10
@(private)
CRASH_WORDS :: 32
@(private)
CRASH_VERSION_V2 :: 2
@(private)
TASK_WORDS :: 16
@(private)
SYMBOL_WORDS :: 8
@(private = "file")
PAGE_BYTES :: 4096
@(private = "file")
SYMBOL_CAPACITY :: 1024

Kernel_Error :: enum {
	None,
	No_Kernel, // the info block's magic is not "C32K"
	Bad_Version, // a kernel interface other than v2 at 00001000 or v1 at 003FFF00
	Bad_Layout, // a misaligned record, one past RAM, a task or symbol capacity out of range, or a bad map
	Truncated_Symbols, // a symbol count above the capacity, or a table that leaves RAM
	Corrupt_Record, // a current task id, task entry, symbol shim or crash record field out of range
}

// The info block. The layout words are info block v2's, and for a v1 kernel those of its fixed map,
// with the pool where its heaps were and the RAM size of the machine.
Kernel_Info :: struct {
	version, crash_record, task_table, task_capacity: u32,
	symbol_table, symbol_count, symbol_capacity:      u32,
	current_task, ticks:                              u32,
	pool_start, pool_end, ram_size, shim_block:       u32,
	crash_version:                                    u32,
	console_record:                                   u32, // word 18, 0 before kernel-v6
}

// The info block v2 at 00001000, or when that holds no magic the v1 block at 003FFF00.
read_kernel_info :: proc(machine: ^Machine) -> (info: Kernel_Info, error: Kernel_Error) {
	info, error = read_info_words(machine, KERNEL_INFO_ADDRESS, INFO_WORDS, KERNEL_VERSION)
	if error == .No_Kernel {
		info, error = read_info_words(machine, KERNEL_INFO_ADDRESS_V1, V1_INFO_WORDS, 1)
		info.pool_start, info.pool_end = V1_POOL_START, V1_POOL_END
		info.ram_size, info.shim_block = machine.ram_bytes, V1_SHIM_BLOCK
	}
	if error != .None {
		return {}, error
	}
	return check_info(machine, info)
}

@(private = "file")
read_info_words :: proc(
	machine: ^Machine,
	address: u32,
	count: int,
	version: u32,
) -> (
	info: Kernel_Info,
	error: Kernel_Error,
) {
	words := read_words(machine, address, count) or_return
	defer delete(words)
	if words[0] != KERNEL_MAGIC {
		return {}, .No_Kernel
	}
	if words[1] != version {
		return {}, .Bad_Version
	}
	info = Kernel_Info{words[1], words[2], words[3], words[4], words[5], words[6], words[7], words[8], words[9],
		0, 0, 0, 0, 0, 0}
	if count == INFO_WORDS {
		info.pool_start, info.pool_end, info.ram_size, info.shim_block = words[10], words[11], words[12], words[13]
		info.crash_version, info.console_record = words[14], words[18]
	}
	return info, .None
}

@(private = "file")
check_info :: proc(machine: ^Machine, info: Kernel_Info) -> (Kernel_Info, Kernel_Error) {
	if info.ram_size != machine.ram_bytes || info.pool_start % PAGE_BYTES != 0 || info.pool_end % PAGE_BYTES != 0 ||
	   info.pool_start >= info.pool_end || info.pool_end > info.ram_size ||
	   !fits(machine, info.shim_block, SYMBOL_CAPACITY * 2) {
		return {}, .Bad_Layout
	}
	if info.crash_version != 0 && info.crash_version != CRASH_VERSION_V2 {
		return {}, .Bad_Version
	}
	if info.task_capacity != KERNEL_TASKS || info.symbol_capacity > SYMBOL_CAPACITY ||
	   !fits(machine, info.crash_record, crash_words(info)) ||
	   !fits(machine, info.task_table, KERNEL_TASKS * TASK_WORDS) {
		return {}, .Bad_Layout
	}
	if info.symbol_count > info.symbol_capacity ||
	   !fits(machine, info.symbol_table, int(info.symbol_count) * SYMBOL_WORDS) {
		return {}, .Truncated_Symbols
	}
	if info.current_task >= KERNEL_TASKS {
		return {}, .Corrupt_Record
	}
	return info, .None
}

@(private)
crash_words :: proc(info: Kernel_Info) -> int {
	return CRASH_WORDS + int(info.crash_version == CRASH_VERSION_V2)
}

// The pool's size in pages, the most a task's heap can have.
pool_pages :: proc(info: Kernel_Info) -> u32 {
	return (info.pool_end - info.pool_start) / PAGE_BYTES
}


// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
