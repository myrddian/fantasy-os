/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:slice"
import cpu "cons32:simulator/bindings"

// The sampled native profile: IR_ADDRESS every period edges, taken by the C batch loop
// (watch.odin) and on single edges (clock_edge). It costs the batch loop a countdown per edge,
// where the exact profile (profile.odin) runs every edge through the host.

PROFILE_DEFAULT_PERIOD :: 1000
PROFILE_MAX_PERIOD :: 1_000_000
// The C loop's sample buffer, drained into the table after each call.
PROFILE_SAMPLE_BUFFER :: 1024
// Distinct sampled addresses. A sample of an address past a full table counts as unplaced.
PROFILE_SAMPLE_SLOTS :: 4096
#assert(PROFILE_SAMPLE_SLOTS & (PROFILE_SAMPLE_SLOTS - 1) == 0)

Profile_Mode :: enum {
	Sampled,
	Exact,
}

Profile_Options :: struct {
	mode:   Profile_Mode,
	// Edges between samples, 1 to PROFILE_MAX_PERIOD, or 0 for PROFILE_DEFAULT_PERIOD.
	period: u32,
}

@(private)
Sample_Slot :: struct {
	address: u32,
	samples: u64, // zero for an empty slot
}

@(private)
Sample_Profile :: struct {
	present, active:        bool,
	period, countdown:      u32,
	start_clock, end_clock: u64,
	samples, unplaced:      u64,
	sampled:                u32,
	buffer:                 [PROFILE_SAMPLE_BUFFER]u32,
	slots:                  [PROFILE_SAMPLE_SLOTS]Sample_Slot,
}

Sample_Row :: struct {
	address: u32,
	samples: u64,
}

Sample_Report :: struct {
	active:                 bool,
	period:                 u32,
	start_clock, end_clock: u64,
	samples, unplaced:      u64,
	// Every sampled address, most samples first and then by address. The caller owns it.
	rows:                   []Sample_Row,
}

@(private)
start_samples :: proc(machine: ^Machine, period: u32) {
	sampler := &machine.samples
	sampler^ = {}
	sampler.present = true
	sampler.active = true
	sampler.period = period
	sampler.countdown = period
	sampler.start_clock = cpu.cons32_cpu_observe(machine.cpu_state, .Clocks)
}

// The sampled report, rows allocated with allocator. False when no sampled profile has started.
profile_samples :: proc(machine: ^Machine, allocator := context.allocator) -> (Sample_Report, bool) {
	sampler := &machine.samples
	if !sampler.present {
		return {}, false
	}
	report := Sample_Report{
		active = sampler.active,
		period = sampler.period,
		start_clock = sampler.start_clock,
		end_clock = sampler.end_clock,
		samples = sampler.samples,
		unplaced = sampler.unplaced,
		rows = make([]Sample_Row, sampler.sampled, allocator),
	}
	if sampler.active {
		report.end_clock = cpu.cons32_cpu_observe(machine.cpu_state, .Clocks)
	}
	count := 0
	for slot in sampler.slots {
		if slot.samples != 0 {
			report.rows[count] = {slot.address, slot.samples}
			count += 1
		}
	}
	slice.sort_by(report.rows, proc(a, b: Sample_Row) -> bool {
		return a.samples > b.samples || a.samples == b.samples && a.address < b.address
	})
	return report, true
}

// One single edge of a sampled profile, the C loop's countdown run by the host.
@(private)
sample_edge :: proc(machine: ^Machine) {
	sampler := &machine.samples
	sampler.countdown -= 1
	if sampler.countdown == 0 {
		sampler.countdown = sampler.period
		record_sample(sampler, observe(machine.cpu_state, .IR_Address))
	}
}

@(private)
record_samples :: proc(sampler: ^Sample_Profile, addresses: []u32) {
	for address in addresses {
		record_sample(sampler, address)
	}
}

// Adds one sample to the open-addressed table, probing from a hash of the halfword address.
@(private = "file")
record_sample :: proc(sampler: ^Sample_Profile, address: u32) {
	sampler.samples += 1
	index := ((address >> 1) * 0x9e3779b1) >> 20
	for _ in 0..<PROFILE_SAMPLE_SLOTS {
		slot := &sampler.slots[index & (PROFILE_SAMPLE_SLOTS - 1)]
		if slot.samples == 0 {
			slot^ = {address, 1}
			sampler.sampled += 1
			return
		}
		if slot.address == address {
			slot.samples += 1
			return
		}
		index += 1
	}
	sampler.unplaced += 1
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
