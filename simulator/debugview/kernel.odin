/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "core:fmt"
import "cons32:simulator/machine"

// The kernel's records and symbols (read_kernel_view, resolve_address, find_symbol), read once
// per stop and cached, so that a pane redraw does not re-read every record. Any run, step or
// memory write drops the cache, and so does a clock that moved since it was read.

Kernel_Cache :: struct {
	read:  bool,
	clock: u64,
	view:  machine.Kernel_View,
	error: machine.Kernel_Error,
	live:  []machine.Task_Entry,
}

// The Tasks pane's state. valid is false when the machine runs no CONS-32 kernel, or its info
// block or records are unusable, and error says which. tasks are the live entries in id order,
// and a crash sequence of 0 means no crash. Everything belongs to the view's cache and stays
// valid until the machine next runs or memory is written.
Kernel_State :: struct {
	valid: bool,
	error: string,
	info:  machine.Kernel_Info,
	tasks: []machine.Task_Entry,
	crash: machine.Crash_Record,
}

kernel :: proc(v: ^Debug_View) -> Kernel_State {
	cache := cached(v)
	if cache.error != .None {
		return {error = kernel_error_text(cache.error)}
	}
	return {valid = true, info = cache.view.info, tasks = cache.live, crash = cache.view.crash}
}

// The name+offset an address belongs to, with a decimal offset as the shell's sym prints it, or
// "" when it belongs to nothing or there is no valid kernel. It is allocated with
// context.temp_allocator.
resolve :: proc(v: ^Debug_View, address: u32) -> string {
	cache := cached(v)
	if cache.error != .None {
		return ""
	}
	place, found := machine.resolve_address(cache.view, address)
	return fmt.tprintf("%s+%d", place.name, place.offset) if found else ""
}

Symbol_Details :: struct {
	place: machine.Symbol_Place,
	object: Maybe(machine.Placed_Symbol),
}

symbol_details :: proc(v: ^Debug_View, address: u32) -> (Symbol_Details, bool) {
	cache := cached(v)
	if cache.error != .None {
		return {}, false
	}
	place, found := machine.resolve_address(cache.view, address)
	if !found {
		return {}, false
	}
	details := Symbol_Details{place = place}
	for symbol in cache.view.kernel {
		if symbol.address == place.target {
			details.object = symbol
			if symbol.name == place.name {
				break
			}
		}
	}
	return details, true
}

// The name+offset of a crash record address (its PC or a backtrace entry) as it was when the
// task crashed, through resolve_crash_address as MCP's crash_report uses it: a program loaded
// into the crashed program's freed block since does not take the name. "" when it belongs to
// nothing then, or there is no valid kernel. It is allocated with context.temp_allocator.
resolve_crash :: proc(v: ^Debug_View, address: u32) -> string {
	cache := cached(v)
	if cache.error != .None {
		return ""
	}
	place, found := machine.resolve_crash_address(cache.view, address)
	return fmt.tprintf("%s+%d", place.name, place.offset) if found else ""
}

// The address of the kernel symbol named name: its function's target. A withdrawn symbol has
// none.
lookup :: proc(v: ^Debug_View, name: string) -> (u32, bool) {
	cache := cached(v)
	if cache.error != .None {
		return 0, false
	}
	symbol, found := machine.find_symbol(cache.view, name)
	return symbol.target, found && symbol.target != 0
}

// Drops the cached kernel view.
invalidate :: proc(v: ^Debug_View) {
	if v.cache.read {
		context.allocator = v.allocator
		delete(v.cache.live)
		machine.destroy_kernel_view(&v.cache.view)
	}
	v.cache = {}
}

// The kernel view as of the current clock, read on first use.
@(private = "file")
cached :: proc(v: ^Debug_View) -> ^Kernel_Cache {
	clock := machine.inspect(v.machine).clocks
	if v.cache.read && v.cache.clock != clock {
		invalidate(v)
	}
	if !v.cache.read {
		context.allocator = v.allocator
		v.cache.view, v.cache.error = machine.read_kernel_view(v.machine)
		if v.cache.error == .None {
			v.cache.live = machine.live_tasks(v.cache.view)
		}
		v.cache.clock = clock
		v.cache.read = true
	}
	return &v.cache
}

@(private = "file")
kernel_error_text :: proc(error: machine.Kernel_Error) -> string {
	switch error {
	case .No_Kernel:
		return "no CONS-32 kernel: no info block at 00001000 or 003FFF00 has the C32K magic"
	case .Bad_Version:
		return "unsupported kernel interface version in the info block"
	case .Bad_Layout:
		return "the info block places a kernel record outside RAM or misaligned"
	case .Truncated_Symbols:
		return "the kernel symbol table is truncated"
	case .Corrupt_Record:
		return "a kernel record holds a value out of range"
	case .None:
	}
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
