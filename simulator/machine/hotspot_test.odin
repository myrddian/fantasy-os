/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:slice"
import "core:testing"

@(test)
hotspots_follow_guest_edges_across_steps_breakpoints_and_batches :: proc(t: ^testing.T) {
	scalar, batch: Machine
	defer destroy(&scalar)
	defer destroy(&batch)
	b: Builder
	mark(&b, "work")
	hot := builder_pc(&b)
	lit(&b, 42)
	op(&b, .DROP, .NOP)
	branch(&b, .JMP, "work")
	image := finish(&b)
	defer delete(image)
	for m in ([?]^Machine{&scalar, &batch}) {
		if !testing.expect(t, init(m) && load_native(m, image) && hotspot_start(m, 13, 847)) {
			return
		}
		testing.expect(t, set_breakpoint(m, hot))
	}
	// The independent MCP periodic sampler observes the same breakpoint and run edges.
	testing.expect(t, profile_start(&batch, {period = 1}))
	for _ in 0..<4 {
		act, why := run_until(&batch, 500)
		exp, goal := single_edge_run(&scalar, 500, true)
		testing.expect_value(t, why, Stop_Reason.Breakpoint)
		testing.expect_value(t, why, goal)
		testing.expect_value(t, act, exp)
	}
	testing.expect(t, clear_breakpoint(&batch, hot))
	budget: u32 = 5000
	testing.expect_value(t, run(&batch, budget, false), scalar_budget(&scalar, budget))
	a, _ := hotspot_read(&batch)
	bb, _ := hotspot_read(&scalar)
	testing.expect_value(t, a.clocks, inspect(&batch).clocks)
	testing.expect_value(t, a.samples, bb.samples)
	testing.expect_value(t, a.idle, 0)
	testing.expect(t, slice.equal(a.pcs, bb.pcs))
	testing.expect(t, a.samples >= a.clocks / 13 && a.samples <= a.clocks / 13 + 1)
}

@(test)
hotspots_separate_parked_edges_and_clear_on_restore :: proc(t: ^testing.T) {
	m: Machine
	if !testing.expect(t, init(&m)) {
		return
	}
	defer destroy(&m)
	image, _ := wait_program(false)
	defer delete(image)
	if !enter_interrupt_wait(t, &m, image) || !testing.expect(t, hotspot_start(&m, 5, 0)) {
		return
	}
	data := make([]byte, snapshot_size(&m))
	defer delete(data)
	testing.expect(t, save_snapshot(&m, data))
	run_vblanks(&m, 1)
	run(&m, 29, false)
	a, _ := hotspot_read(&m)
	testing.expect(t, a.samples > 0 && a.samples == a.idle)
	testing.expect_value(t, len(a.pcs), 0)
	testing.expect(t, !restore_snapshot(&m, data[:15]))
	b, _ := hotspot_read(&m)
	testing.expect_value(t, a.samples, b.samples)
	testing.expect(t, restore_snapshot(&m, data))
	after, ok := hotspot_read(&m)
	testing.expect(t, ok && after.clocks == 0 && after.samples == 0)
	run_vblanks(&m, 1)
	run(&m, 29, false)
	replay, _ := hotspot_read(&m)
	testing.expect_value(t, a.samples, replay.samples)
}

@(test)
hotspots_separate_boot_and_stop_counting_at_halt :: proc(t: ^testing.T) {
	m: Machine
	if !testing.expect(t, init(&m)) {
		return
	}
	defer destroy(&m)
	_, initial := hotspot_read(&m)
	testing.expect(t, !initial)
	testing.expect(t, !hotspot_start(&m, 0))
	testing.expect(t, !hotspot_start(&m, PROFILE_MAX_PERIOD + 1))
	testing.expect(t, hotspot_start(&m, 1))
	testing.expect(t, !hotspot_start(&m))
	result := run(&m, 10_000, false)
	run(&m, 10_000, false)
	report, _ := hotspot_read(&m)
	testing.expect_value(t, report.samples, result.clocks)
	testing.expect_value(t, report.unknown, result.clocks)
	testing.expect(t, report.idle == 0 && len(report.pcs) == 0)
}

@(test)
hotspot_windows_vary_and_full_reservoir_accepts_late_code :: proc(t: ^testing.T) {
	m: Machine
	if !testing.expect(t, init(&m) && hotspot_start(&m, 16, 123)) {
		return
	}
	defer destroy(&m)
	p := m.hotspot
	offsets: bit_set[0..=15]
	for _ in 0..<256 {
		offsets += {int(15 - p.tail)}
		hotspot_schedule(p)
	}
	testing.expect_value(t, card(offsets), 16)
	for i in 0..<2 * HOTSPOT_CAPACITY {
		p.samples += 1
		hotspot_running_pc(p, 0x4000 if i < HOTSPOT_CAPACITY else 0x8000)
	}
	report, _ := hotspot_read(&m)
	testing.expect_value(t, len(report.pcs), HOTSPOT_CAPACITY)
	late := 0
	for pc in report.pcs {
		late += int(pc == 0x8000)
	}
	testing.expect(t, late > HOTSPOT_CAPACITY / 3 && late < 2 * HOTSPOT_CAPACITY / 3)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
