/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

// Host-only bus-idle measurement (ABI v18). The CPU counts the edges that leave the main bus
// free. An idle edge presents no transaction and latches none for the MIR. Its prefetch subset
// latches a prefetch, and its empty subset latches nothing. A trace steps one edge at a time and
// adds the run lengths of consecutive free edges. It is for benches, never for test assertions.

import "core:fmt"
import cpu "cons32:simulator/bindings"

Bus_Idle :: struct {
	edges, idle, prefetch, empty: u64,
}

// Runs of 1 to RUN_EXACT edges are counted by length, longer ones together.
RUN_EXACT :: 64

Run_Histogram :: struct {
	runs:    [RUN_EXACT + 1]u64, // runs[n] runs of n edges, runs[0] runs longer than RUN_EXACT
	long:    u64, // the edges in runs longer than RUN_EXACT
	longest: u64,
	current: u64,
}

// Runs of idle and of empty edges while the CPU runs. Edges parked in Interrupt_Wait are free
// trivially, so they are counted apart and end a run.
Idle_Trace :: struct {
	counts:      Bus_Idle,
	idle, empty: Run_Histogram,
	parked:      u64,
}

bus_idle :: proc(machine: ^Machine) -> Bus_Idle {
	state := machine.cpu_state
	return {
		edges = cpu.cons32_cpu_observe(state, .Clocks),
		idle = cpu.cons32_cpu_observe(state, .Idle_Edges),
		prefetch = cpu.cons32_cpu_observe(state, .Idle_Prefetch_Edges),
		empty = cpu.cons32_cpu_observe(state, .Idle_Empty_Edges),
	}
}

bus_idle_since :: proc(after, before: Bus_Idle) -> Bus_Idle {
	return {
		edges = after.edges - before.edges,
		idle = after.idle - before.idle,
		prefetch = after.prefetch - before.prefetch,
		empty = after.empty - before.empty,
	}
}

@(private)
run_extend :: proc(histogram: ^Run_Histogram, free: bool) {
	if free {
		histogram.current += 1
		return
	}
	length := histogram.current
	if length == 0 {
		return
	}
	if length <= RUN_EXACT {
		histogram.runs[length] += 1
	} else {
		histogram.runs[0] += 1
		histogram.long += length
	}
	histogram.longest = max(histogram.longest, length)
	histogram.current = 0
}

// Steps up to edges edges, or to an idle tick, and adds their counts and runs to trace. A run
// still open at the end continues into the next call. Returns false on an idle tick.
trace_bus_idle :: proc(machine: ^Machine, trace: ^Idle_Trace, edges: u64) -> bool {
	start := bus_idle(machine)
	before := start
	defer trace.counts = add_counts(trace.counts, bus_idle_since(before, start))
	for _ in 0 ..< edges {
		if clock_edge(machine, nil) == .Idle {
			return false
		}
		after := bus_idle(machine)
		phase := cpu.Phase(cpu.cons32_cpu_observe(machine.cpu_state, .Phase))
		empty := after.empty != before.empty
		idle := empty || after.prefetch != before.prefetch
		parked := empty && phase == .Interrupt_Wait
		trace.parked += u64(parked)
		run_extend(&trace.idle, idle && !parked)
		run_extend(&trace.empty, empty && !parked)
		before = after
	}
	return true
}

// Ends the open runs, so the histograms are complete.
close_idle_trace :: proc(trace: ^Idle_Trace) {
	run_extend(&trace.idle, false)
	run_extend(&trace.empty, false)
}

@(private)
add_counts :: proc(a, b: Bus_Idle) -> Bus_Idle {
	return {a.edges + b.edges, a.idle + b.idle, a.prefetch + b.prefetch, a.empty + b.empty}
}

@(private)
percent :: proc(part, whole: u64) -> f64 {
	return 100 * f64(part) / f64(max(whole, 1))
}

// "idle A% (prefetch B%, empty C%)" of all edges.
bus_idle_text :: proc(counts: Bus_Idle) -> string {
	return fmt.tprintf("idle %.2f%% (prefetch %.2f%%, empty %.2f%%) of %d edges",
	                   percent(counts.idle, counts.edges), percent(counts.prefetch, counts.edges),
	                   percent(counts.empty, counts.edges), counts.edges)
}

@(private)
bucket_edges :: proc(histogram: Run_Histogram, low, high: int) -> (edges: u64) {
	for length in low ..= min(high, RUN_EXACT) {
		edges += u64(length) * histogram.runs[length]
	}
	if high > RUN_EXACT {
		edges += histogram.long
	}
	return
}

// Back-to-back transactions of size edges that fit inside the runs without crossing one, and
// how many of them are in runs longer than RUN_EXACT. Those come from the runs' total, less
// than one slot too many per run.
@(private)
run_slots :: proc(histogram: Run_Histogram, size: int) -> (slots, long: u64) {
	long = histogram.long / u64(size)
	slots = long
	for length in size ..= RUN_EXACT {
		slots += u64(length / size) * histogram.runs[length]
	}
	return
}

// The share of free edges in runs of 1, 2, 3, 4-7, 8-15, 16-64 and longer, the edges in runs of
// 3 or more as a share of all edges, the median run, the longest, and the 3-edge and 2-edge
// slots with the 3-edge slots that lie in runs longer than RUN_EXACT.
run_text :: proc(histogram: Run_Histogram, total: u64) -> string {
	free := bucket_edges(histogram, 1, RUN_EXACT + 1)
	spans := [?][2]int {
		{1, 1}, {2, 2}, {3, 3}, {4, 7}, {8, 15}, {16, RUN_EXACT}, {RUN_EXACT + 1, RUN_EXACT + 1},
	}
	shares: [len(spans)]f64
	for span, index in spans {
		shares[index] = percent(bucket_edges(histogram, span[0], span[1]), free)
	}
	runs: u64
	for count in histogram.runs {
		runs += count
	}
	median, seen := 0, u64(0)
	for length in 1 ..= RUN_EXACT {
		seen += histogram.runs[length]
		if runs != 0 && 2 * seen >= runs {
			median = length
			break
		}
	}
	RUN_FORMAT ::
		"%d runs, median %d, longest %d | 1:%.1f%% 2:%.1f%% 3:%.1f%% 4-7:%.1f%% 8-15:%.1f%% " +
		"16-64:%.1f%% >64:%.1f%% | runs>=3 hold %.2f%% of all edges | %d 3-edge slots " +
		"(%d in runs >64) | %d 2-edge slots"
	three, three_long := run_slots(histogram, 3)
	two, _ := run_slots(histogram, 2)
	return fmt.tprintf(
		RUN_FORMAT,
		runs, median, histogram.longest, shares[0], shares[1], shares[2], shares[3], shares[4], shares[5],
		shares[6], percent(bucket_edges(histogram, 3, RUN_EXACT + 1), total), three, three_long, two,
	)
}

// Prints the counts and both histograms of a trace under label.
print_idle_trace :: proc(label: string, trace: Idle_Trace) {
	fmt.printfln("%s traced | %s | parked %.2f%%", label, bus_idle_text(trace.counts),
	             percent(trace.parked, trace.counts.edges))
	fmt.printfln("  idle runs:  %s", run_text(trace.idle, trace.counts.edges))
	fmt.printfln("  empty runs: %s", run_text(trace.empty, trace.counts.edges))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
