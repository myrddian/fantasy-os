/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:slice"
import "cons32:simulator/machine"

// The sampled profile's report: its samples grouped by function where the kernel view names the
// address (machine.resolve_address), and by address where it does not.

Sample_Function :: struct {
	// The function's name, or null for an address no symbol covers.
	symbol:    Maybe(string),
	// The function's start, or the address itself when symbol is null.
	address:   u32,
	samples:   u64,
	addresses: u32,
}

Sample_Reply :: struct {
	version:                u32,
	mode:                   string,
	active:                 bool,
	period:                 u32,
	start_clock, end_clock: u64,
	samples, unplaced:      u64,
	functions:              []Sample_Function,
	next:                   Maybe(u32),
}

@(private)
read_samples :: proc(system: ^machine.Machine, call: Reply, from: u32) -> bool {
	report, _ := machine.profile_samples(system, context.temp_allocator)
	view, error := machine.read_kernel_view(system)
	defer if error == .None {
		machine.destroy_kernel_view(&view)
	}
	functions := group_samples(report.rows, view, error == .None)
	reply := Sample_Reply{
		version = 2,
		mode = "sampled",
		active = report.active,
		period = report.period,
		start_clock = report.start_clock,
		end_clock = report.end_clock,
		samples = report.samples,
		unplaced = report.unplaced,
	}
	first := min(int(from), len(functions))
	last := min(first + PROFILE_PAGE_ROWS, len(functions))
	reply.functions = functions[first:last]
	if last < len(functions) {
		reply.next = u32(last)
	}
	return tool_result(call, reply)
}

// Groups rows by the function each address resolves to, most samples first. The result and its
// names are temporary and live as long as the view.
@(private = "file")
group_samples :: proc(rows: []machine.Sample_Row, view: machine.Kernel_View, named: bool) -> []Sample_Function {
	groups := make([dynamic]Sample_Function, 0, len(rows), context.temp_allocator)
	index := make(map[u32]int, len(rows), context.temp_allocator)
	for row in rows {
		place: machine.Symbol_Place
		found := false
		if named {
			place, found = machine.resolve_address(view, row.address)
		}
		if !found {
			append(&groups, Sample_Function{address = row.address, samples = row.samples, addresses = 1})
			continue
		}
		start := row.address - place.offset
		slot, seen := index[start]
		if !seen {
			slot = len(groups)
			index[start] = slot
			append(&groups, Sample_Function{symbol = place.name, address = start})
		}
		groups[slot].samples += row.samples
		groups[slot].addresses += 1
	}
	slice.sort_by(groups[:], proc(a, b: Sample_Function) -> bool {
		return a.samples > b.samples || a.samples == b.samples && a.address < b.address
	})
	return groups[:]
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
