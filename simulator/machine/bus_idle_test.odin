/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

@(private = "file")
counts_since :: proc(system: ^Machine, start: Bus_Idle) -> Bus_Idle {
	return bus_idle_since(bus_idle(system), start)
}

// The quiet-edge skip counts a parked stretch in bulk. It must match the scalar loop edge for
// edge, through the timer's wake, the handler's bus traffic and HALT, so it never skips an edge
// on which the CPU used the bus.
@(test)
bus_idle_quiet_skip_matches_scalar_edges :: proc(t: ^testing.T) {
	PERIOD :: 12001
	scalar, batch: Machine
	if !testing.expect(t, init(&scalar)) {
		return
	}
	defer destroy(&scalar)
	if !testing.expect(t, init(&batch)) {
		return
	}
	defer destroy(&batch)
	image, _ := wait_program(true)
	defer delete(image)
	if !enter_interrupt_wait(t, &scalar, image) {
		return
	}
	devices := &scalar.devices[0]
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, TIMER0_PERIOD, PERIOD, 15), cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, IRQ_ENABLE, 1, 15), cpu.BUS_READY)
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	if !testing.expect(t, save_snapshot(&scalar, snapshot) && restore_snapshot(&batch, snapshot)) {
		return
	}
	scalar_start := bus_idle(&scalar)
	batch_start := bus_idle(&batch)
	testing.expect_value(t, batch_start, Bus_Idle{edges = batch_start.edges})

	parked := scalar_budget(&scalar, PERIOD - 1)
	testing.expect_value(t, run(&batch, PERIOD - 1, false), parked)
	quiet := counts_since(&batch, batch_start)
	testing.expect_value(t, quiet, Bus_Idle{PERIOD - 1, PERIOD - 1, 0, PERIOD - 1})
	testing.expect_value(t, counts_since(&scalar, scalar_start), quiet)

	finished := scalar_budget(&scalar, 2000)
	testing.expect_value(t, run(&batch, 2000, false), finished)
	testing.expect_value(t, finished.state.phase, cpu.Phase.Halted)
	whole := counts_since(&batch, batch_start)
	testing.expect_value(t, counts_since(&scalar, scalar_start), whole)
	testing.expect(t, whole.idle < whole.edges, "the handler's loads and stores use the bus")
	testing.expect_value(t, whole.idle, whole.prefetch + whole.empty)
}

@(test)
bus_idle_trace_matches_counters :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	image, _ := wait_program(false)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	trace: Idle_Trace
	testing.expect(t, trace_bus_idle(&system, &trace, 200) && trace_bus_idle(&system, &trace, 100))
	close_idle_trace(&trace)
	testing.expect_value(t, trace.counts.edges, 300)
	testing.expect_value(t, trace.counts.idle, trace.counts.prefetch + trace.counts.empty)
	traced: u64
	for count, length in trace.idle.runs {
		traced += u64(length) * count
	}
	testing.expect_value(t, traced + trace.idle.long + trace.parked, trace.counts.idle)
	testing.expect(t, trace.parked > 0, "the trace parks in WAITIRQ")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
