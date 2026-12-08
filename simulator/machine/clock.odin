/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

@(private)
run :: proc(machine: ^Machine, limit: u32, stop_on_retire: bool, trace_bus: Bus_Trace = nil) -> Run_Result {
	if !stop_on_retire && trace_bus == nil && !machine.profile.active {
		clocks, retired, _ := batch_edges(machine, limit)
		return {u64(clocks), u64(retired), inspect(machine)}
	}
	result: Run_Result
	for result.clocks < u64(limit) {
		event := clock_edge(machine, trace_bus)
		if event == .Idle {
			break
		}
		result.clocks += 1
		if event == .Retired {
			result.retired += 1
			if stop_on_retire {
				break
			}
		}
		if event == .Trapped {
			break
		}
	}
	result.state = inspect(machine)
	return result
}

@(private)
batch_edges :: proc(machine: ^Machine, limit: u32, stop_at_terminal := false) -> (u32, u32, cpu.Event) {
	clocks, retired, event, _ := run_batch(machine, limit, stop_at_terminal, false)
	return clocks, retired, event
}

@(private)
run_batch :: proc(
	machine: ^Machine,
	limit: u32,
	stop_at_terminal, breakpoints: bool,
) -> (clocks, retired: u32, event: cpu.Event, hit: bool) {
	if machine.hotspot == nil {
		return batch_segment(machine, limit, stop_at_terminal, breakpoints)
	}
	for clocks < limit {
		budget := min(machine.hotspot.remaining, limit - clocks)
		edges, words: u32
		edges, words, event, hit = batch_segment(machine, budget, stop_at_terminal, breakpoints)
		clocks += edges
		retired += words
		hotspot_advance(machine, edges)
		if event == .Idle || event == .Trapped || clocks == limit {
			break
		}
		if event == .Retired && terminal_phase(machine) {
			if !stop_at_terminal {
				event = .Idle
			}
			break
		}
		if hit {
			break
		}
	}
	return
}

@(private = "file")
batch_segment :: proc(
	machine: ^Machine,
	limit: u32,
	stop_at_terminal, breakpoints: bool,
) -> (u32, u32, cpu.Event, bool) {
	if breakpoints || machine.samples.active {
		return watched_edges(machine, limit, stop_at_terminal, breakpoints)
	}
	clocks, retired: u32
	event := cpu.cons32_machine_run(
		machine.cpu_state, &machine.ram[0], &machine.rom[0], machine.ram_bytes, &machine.devices[0],
		limit, u32(stop_at_terminal), &clocks, &retired,
	)
	return clocks, retired, event, false
}

// Advance the same C machine edge as a batch, with optional host observations afterward.
@(private)
clock_edge :: proc(machine: ^Machine, trace_bus: Bus_Trace) -> cpu.Event {
	bus: cpu.Machine_Bus_Report
	event := cpu.cons32_machine_step(
		machine.cpu_state, &machine.ram[0], &machine.rom[0], machine.ram_bytes, &machine.devices[0],
		&bus if trace_bus != nil else nil,
	)
	if event == .Idle {
		return event
	}
	if machine.profile.active {
		profile_edge(machine)
	}
	if machine.samples.active {
		sample_edge(machine)
	}
	if machine.hotspot != nil {
		hotspot_advance(machine, 1)
	}
	if trace_bus != nil && bus.source == 1 {
		response := u64(bus.reply_high) << 32 | u64(bus.reply_low)
		ready := (response & cpu.BUS_READY) != 0
		trace_bus({
			clock = cpu.cons32_cpu_observe(machine.cpu_state, .Clocks),
			request = {bus.command, bus.address, bus.data, bus.lanes, bus.waited},
			ready = ready,
			failed = ready && (response & cpu.BUS_ERROR) != 0,
			refusal = u32((response >> cpu.BUS_REFUSAL_SHIFT) & cpu.BUS_REFUSAL_MASK),
			data = bus.reply_low,
		})
	}
	return event
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
