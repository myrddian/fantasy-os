/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:mem"
import "core:os"
import "core:strings"
import "core:testing"

@(test)
hotspot_report_keeps_lowest_pc_first_on_ties :: proc(t: ^testing.T) {
	m: Machine
	if !testing.expect(t, init(&m)) {
		return
	}
	defer destroy(&m)
	pcs := [?]u32{0x30, 0x10, 0x20, 0x30}
	table, named := rank_hotspots(&m, pcs[:])
	testing.expect(t, !named && !table.mapped)
	testing.expect_value(t, table.top[0].pc, 0x30)
	testing.expect_value(t, table.top[0].count, 2)
	testing.expect_value(t, table.top[1].pc, 0x10)
	testing.expect_value(t, table.top[2].pc, 0x20)
	testing.expect_value(t, pcs[0], 0x30)
}

@(test)
full_hotspot_reservoir_and_report_fit_memory_budget :: proc(t: ^testing.T) {
	file, err := os.create_temp_file("", "cons32-hotspots-*")
	if !testing.expect_value(t, err, nil) {
		return
	}
	path := strings.clone(os.name(file))
	defer delete(path)
	os.close(file)
	defer os.remove(path)
	tracker: mem.Tracking_Allocator
	mem.tracking_allocator_init(&tracker, context.allocator)
	defer mem.tracking_allocator_destroy(&tracker)
	context.allocator = mem.tracking_allocator(&tracker)
	m: Machine
	if !testing.expect(t, init(&m)) {
		return
	}
	defer destroy(&m)
	baseline := tracker.current_memory_allocated
	tracker.peak_memory_allocated = baseline
	if !testing.expect(t, hotspot_start(&m)) {
		return
	}
	// Maximize distinct PCs, so report generation has to rank a full reservoir.
	m.hotspot.samples = HOTSPOT_CAPACITY
	for &pc, i in m.hotspot.pcs {
		pc = u32(i * 2)
	}
	testing.expect(t, write_hotspots(&m, path))
	testing.expect(t, tracker.peak_memory_allocated - baseline < 1 << 20)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
