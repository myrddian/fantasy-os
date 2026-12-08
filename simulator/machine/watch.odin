/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

#assert(MAX_BREAKPOINTS <= cpu.WATCH_MAX_BREAKPOINTS)

// Runs up to limit edges in the C batch loop with the host watching (spec/abi/c-odin-v19.md):
// the breakpoints when use_breakpoints is set, and the sampled profile when one is active. It is
// the same run edge for edge as batch_edges and stops after the edge a breakpoint hits, which is
// the edge the single-edge loop of debug_run stops at. A full sample buffer splits the run into
// several C calls, which leaves no trace: every state is current between them.
@(private)
watched_edges :: proc(
	machine: ^Machine,
	limit: u32,
	stop_at_terminal, use_breakpoints: bool,
) -> (
	clocks, retired: u32,
	event: cpu.Event,
	hit: bool,
) {
	points := &machine.breakpoints
	sampler := &machine.samples
	count := u32(points.count) if use_breakpoints else 0
	period := sampler.period if sampler.active else 0
	for clocks < limit {
		results: [cpu.WATCH_RESULT_WORDS]u32
		event = cpu.cons32_machine_run_watched(
			machine.cpu_state, &machine.ram[0], &machine.rom[0], machine.ram_bytes, &machine.devices[0],
			limit - clocks, u32(stop_at_terminal), &points.addresses[0], count, period, &sampler.countdown,
			&sampler.buffer[0], PROFILE_SAMPLE_BUFFER, &results,
		)
		clocks += results[cpu.Watch_Result.Clocks]
		retired += results[cpu.Watch_Result.Retired]
		taken := results[cpu.Watch_Result.Samples]
		record_samples(sampler, sampler.buffer[:taken])
		hit = results[cpu.Watch_Result.Hit] != 0
		if hit || event == .Idle || event == .Trapped || period == 0 || taken < PROFILE_SAMPLE_BUFFER {
			break
		}
		if stop_at_terminal && terminal_phase(machine) {
			break
		}
	}
	return
}

@(private)
terminal_phase :: proc(machine: ^Machine) -> bool {
	phase := cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
	return phase == .Halted || phase == .Faulted
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
