/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:math/rand"
import cpu "cons32:simulator/bindings"

// At 16 MHz, the default picks one guest edge in each millisecond.
HOTSPOT_DEFAULT_PERIOD :: 16_000
HOTSPOT_CAPACITY :: 32_768

@(private)
Hotspot_Profile :: struct {
	period, remaining, tail: u32,
	seed, clocks, samples:   u64,
	idle, unknown:           u64,
	timing, selection:       rand.Default_Random_State,
	pcs:                     [HOTSPOT_CAPACITY]u32,
}

#assert(size_of(Hotspot_Profile) + size_of(Native_Profile) + size_of(Sample_Profile) < 1 << 20)

Hotspot_Report :: struct {
	period:        u32,
	seed, clocks:  u64,
	samples:       u64,
	idle, unknown: u64,
	// Borrowed running-PC reservoir, valid until the next run, load, restore or destroy.
	pcs:           []u32,
}

// Independent of the MCP periodic/exact profiler. The host owns the allocation.
hotspot_start :: proc(machine: ^Machine, period: u32 = HOTSPOT_DEFAULT_PERIOD, seed: u64 = 1) -> bool {
	if machine.hotspot != nil || period == 0 || period > PROFILE_MAX_PERIOD {
		return false
	}
	profile, err := new(Hotspot_Profile, machine.allocator)
	if err != nil {
		return false
	}
	machine.hotspot = profile
	profile.period = period
	profile.seed = seed
	hotspot_restart(machine)
	return true
}

hotspot_read :: proc(machine: ^Machine) -> (Hotspot_Report, bool) {
	p := machine.hotspot
	if p == nil {
		return {}, false
	}
	count := min(p.samples - p.idle - p.unknown, HOTSPOT_CAPACITY)
	return {
		period = p.period, seed = p.seed, clocks = p.clocks, samples = p.samples,
		idle = p.idle, unknown = p.unknown, pcs = p.pcs[:count],
	}, true
}

// A new CPU timeline gets fresh counters and the same repeatable random positions.
@(private)
hotspot_restart :: proc(machine: ^Machine) {
	p := machine.hotspot
	if p == nil {
		return
	}
	p.clocks = 0
	p.samples = 0
	p.unknown = 0
	p.idle = 0
	p.tail = 0
	p.timing = rand.create(p.seed)
	p.selection = rand.create(~p.seed)
	hotspot_schedule(p)
}

@(private)
hotspot_schedule :: proc(p: ^Hotspot_Profile) {
	// Pick one uniform position in each nonoverlapping window. Deadlines depend only on
	// guest edges, even if execution is paused or the runner changes batch size.
	offset := 1 + rand.uint32_max(p.period, rand.default_random_generator(&p.timing))
	p.remaining = p.tail + offset
	p.tail = p.period - offset
}

@(private)
hotspot_running_pc :: proc(p: ^Hotspot_Profile, pc: u32) {
	running := p.samples - p.unknown - p.idle
	index := running - 1
	if index >= HOTSPOT_CAPACITY {
		// Give this PC the same probability as every older running sample after saturation.
		index = rand.uint64_max(running, rand.default_random_generator(&p.selection))
	}
	if index < HOTSPOT_CAPACITY {
		p.pcs[index] = pc
	}
}

// Each caller stops at or before remaining, then observes the CPU after the final edge.
@(private)
hotspot_advance :: proc(machine: ^Machine, edges: u32) {
	p := machine.hotspot
	p.clocks += u64(edges)
	p.remaining -= edges
	if p.remaining != 0 {
		return
	}
	p.samples += 1
	state := machine.cpu_state
	if cpu.Phase(observe(state, .Phase)) == .Interrupt_Wait {
		p.idle += 1
	} else if cpu.cons32_cpu_observe(state, .Native_Count) == 0 {
		p.unknown += 1
	} else {
		hotspot_running_pc(p, observe(state, .IR_Address))
	}
	hotspot_schedule(p)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
