/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:reflect"
import "cons32:native"
import cpu "cons32:simulator/bindings"

PROFILE_OPCODE_COUNT :: 256

@(private)
Native_Profile :: struct {
	present, active:                  bool,
	start_clock, end_clock:          u64,
	dispatches, last_native_count:   u64,
	first_clock, last_clock:        u64,
	last_opcode:                    u32,
	opcodes:                         [PROFILE_OPCODE_COUNT]Profile_Opcode,
}

@(private)
Profile_Opcode :: struct {
	dispatches, clocks: u64,
}

Profile_Row :: struct {
	opcode:              u32,
	mnemonic:            string,
	dispatches:          u64,
	completed_intervals: u64,
	clocks:              u64,
}

Profile_Report :: struct {
	version:           u32,
	active:            bool,
	start_clock:       u64,
	end_clock:         u64,
	dispatches:        u64,
	leading_clocks:    u64,
	attributed_clocks: u64,
	trailing_clocks:   u64,
	trailing_opcode:   Maybe(u32),
	opcodes:           []Profile_Row,
	next_opcode:      u32,
}

// Starts measuring at the current edge. An instruction dispatched before this call is outside
// the sample. A stopped report of either mode can be replaced, while an active session is left
// intact. The default samples IR_ADDRESS every PROFILE_DEFAULT_PERIOD edges in the batch loop
// (profile_sample.odin). The exact mode counts every dispatch and its clocks, but it runs every
// edge through the host and costs about a third of emulator speed. False for an active session
// or a period past PROFILE_MAX_PERIOD.
profile_start :: proc(machine: ^Machine, options := Profile_Options{}) -> bool {
	if machine.profile.active || machine.samples.active || options.period > PROFILE_MAX_PERIOD {
		return false
	}
	profile_clear(machine)
	if options.mode == .Sampled {
		start_samples(machine, options.period if options.period != 0 else PROFILE_DEFAULT_PERIOD)
		return true
	}
	machine.profile = {
		present = true,
		active = true,
		start_clock = cpu.cons32_cpu_observe(machine.cpu_state, .Clocks),
		last_native_count = cpu.cons32_cpu_observe(machine.cpu_state, .Native_Count),
	}
	return true
}

// Freezes at the current edge without advancing the CPU. Repeated stops keep the same report.
profile_stop :: proc(machine: ^Machine) -> bool {
	clock := cpu.cons32_cpu_observe(machine.cpu_state, .Clocks)
	profile := &machine.profile
	if profile.active {
		profile.end_clock = clock
		profile.active = false
	}
	sampler := &machine.samples
	if sampler.active {
		sampler.end_clock = clock
		sampler.active = false
	}
	return profile.present || sampler.present
}

// The mode of the profile that started last, and false when none has started since the last
// load, restore or clear.
profile_mode :: proc(machine: ^Machine) -> (Profile_Mode, bool) {
	if machine.samples.present {
		return .Sampled, true
	}
	return .Exact, machine.profile.present
}

// Drops both profiles. A load or restore of the CPU does this, since the counts no longer apply.
profile_clear :: proc(machine: ^Machine) {
	machine.profile = {}
	machine.samples.present = false
	machine.samples.active = false
	machine.samples.sampled = 0
	machine.samples.slots = {}
}

// The exact report. The caller owns rows, the buffer for this page. Resume at next_opcode, or 256 for the end.
// The prefix and the still-open interval are kept separate from exact inter-dispatch clocks.
profile_read :: proc(machine: ^Machine, from_opcode: u32, rows: []Profile_Row) -> (Profile_Report, bool) {
	profile := &machine.profile
	if !profile.present || len(rows) == 0 || from_opcode >= PROFILE_OPCODE_COUNT {
		return {}, false
	}
	end := profile.end_clock
	if profile.active {
		end = cpu.cons32_cpu_observe(machine.cpu_state, .Clocks)
	}
	report := Profile_Report{
		version = 1,
		active = profile.active,
		start_clock = profile.start_clock,
		end_clock = end,
		dispatches = profile.dispatches,
		leading_clocks = end - profile.start_clock,
		next_opcode = PROFILE_OPCODE_COUNT,
	}
	if profile.dispatches != 0 {
		report.leading_clocks = profile.first_clock - profile.start_clock
		report.attributed_clocks = profile.last_clock - profile.first_clock
		report.trailing_clocks = end - profile.last_clock
		report.trailing_opcode = profile.last_opcode
	}
	count := 0
	for opcode in from_opcode..<PROFILE_OPCODE_COUNT {
		entry := profile.opcodes[opcode]
		if entry.dispatches == 0 {
			continue
		}
		if count == len(rows) {
			report.next_opcode = opcode
			break
		}
		rows[count] = profile_row(opcode, entry, opcode == profile.last_opcode)
		count += 1
	}
	report.opcodes = rows[:count]
	return report, true
}

@(private = "file")
profile_row :: proc(opcode: u32, entry: Profile_Opcode, open: bool) -> Profile_Row {
	completed := entry.dispatches
	if open {
		completed -= 1
	}
	return {opcode, reflect.enum_string(native.Opcode(opcode)), entry.dispatches, completed, entry.clocks}
}

// NATIVE_COUNT advances only when the CPU consumes an opcode. It changes on both a retiring
// microword and a later fetch edge, so the microinstruction event alone cannot identify dispatch.
@(private)
profile_edge :: proc(machine: ^Machine) {
	profile := &machine.profile
	state := machine.cpu_state
	count := cpu.cons32_cpu_observe(state, .Native_Count)
	if count == profile.last_native_count {
		return
	}
	clock := cpu.cons32_cpu_observe(state, .Clocks)
	opcode := observe(state, .IR)
	if profile.dispatches == 0 {
		profile.first_clock = clock
	} else {
		profile.opcodes[profile.last_opcode].clocks += clock - profile.last_clock
	}
	profile.opcodes[opcode].dispatches += 1
	profile.dispatches += 1
	profile.last_native_count = count
	profile.last_clock = clock
	profile.last_opcode = opcode
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
