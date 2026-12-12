/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:slice"
import "core:strings"
import "core:testing"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

@(test)
io_pane_tracks_devices_without_consuming_data :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("push")) {
		return
	}
	debugview.pause(&b.view)
	bench_frame(&b)
	io := pane_text(&b, .IO)
	expect_row(t, io, "IRQ   line 0  pending 00  enable 00")
	expect_row(t, io, "TIMER 1  off")
	expect_row(t, io, "INPUT 0/32  dropped 0  next -")
	expect_row(t, io, "DISK  idle  LBA 0")
	expect_row(t, io, "MAIL  host->guest -  guest->host -")

	set_io_fixture(t, &b.system)

	clock := machine.inspect(&b.system).clocks
	bench_frame(&b)
	io = pane_text(&b, .IO)
	expect_row(t, io, "TIMER 1  1/1 clocks left  expired 0")
	expect_row(t, io, "INPUT 1/32  dropped 0  next 07000041")
	expect_row(t, io, "DISK  busy read  LBA 23")
	expect_row(t, io, "MAIL  host->guest 0000BEEF  guest->host 0000CAFE")
	expect_row(t, io, "VIDEO 1024x768  MODE overlay  cursor 5,7")
	expect_row(t, io, "render busy  frame 0  published 0")
	expect_row(t, io, "SOUND master L 18 R 52  PCM ended 00")
	expect_row(t, io, "PCM play 80  synth gate 20")

	bench_frame(&b)
	for line, row in pane_text(&b, .IO) {
		testing.expect_value(t, line, io[row])
	}
	testing.expect_value(t, machine.inspect(&b.system).clocks, clock)
	address, _ := machine.sound_peek(&b.system, 0)
	testing.expect_value(t, address, 0x20)
	devices := &b.system.devices[0]
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Read, 0xF0051004, 0, 15), cpu.BUS_READY | 0x07000041)
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Read, 0xF0055004, 0, 15), cpu.BUS_READY | 0xBEEF)
	out, present := machine.receive_mail(&b.system)
	testing.expect(t, present)
	testing.expect_value(t, out, 0xCAFE)

	debugview.resume(&b.view)
	testing.expect_value(t, debugview.advance(&b.view, 64), debugview.Stop.Budget)
	bench_frame(&b)
	io = pane_text(&b, .IO)
	expect_row(t, io, "IRQ   line 1  pending 0A  enable 02")
	expect_row(t, io, "TIMER 1  1/1 clocks left  expired 1")
	expect_row(t, io, "INPUT 0/32  dropped 0  next -")
	expect_row(t, io, "DISK  complete  LBA 23")
	expect_row(t, io, "MAIL  host->guest -  guest->host -")
}

@(private = "file")
set_io_fixture :: proc(t: ^testing.T, system: ^machine.Machine) {
	devices := &system.devices[0]
	writes := [][2]u32{
		{0xF0052010, 1}, {0xF005A004, 2},
		{0xF0054200, 23}, {0xF0054208, 1},
		{0xF0055008, 0xCAFE},
		{0xF0056000, 2}, {0xF0056004, 0x0705}, {0xF005C010, 1}, {0xF005C004, 1},
		{0xF005B000, 0x20}, {0xF005B008, 0x3412},
		{0xF005B2C4, 16}, {0xF005B2DC, 1}, {0xF005B548, 0x41}, // channel 7, voice 5
	}
	for pair in writes {
		result := cpu.cons32_devices_bus(devices, .Write, pair.x, pair.y, 15)
		testing.expect_value(t, result, cpu.BUS_READY)
	}
	testing.expect(t, machine.push_input(system, 0x07000041))
	testing.expect(t, machine.send_mail(system, 0xBEEF))
}

@(test)
io_pane_scrolls_when_resized :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	layout_compute(&b.ui.layout, 640, 400)
	x, y := cell_point(&b, .IO, 0, 0)
	hover := Input{mouse_x = x, mouse_y = y}
	panes := default_panes(&b.view)
	run_frame(b.ui, &b.rec, hover, 640, 400, panes)
	run_frame(b.ui, &b.rec, hover, 640, 400, panes)
	testing.expect_value(t, b.ui.doc_line, "Mouse: wheel scrolls I/O state")
	hover.wheel = -100
	run_frame(b.ui, &b.rec, hover, 640, 400, panes)
	expect_row(t, pane_text(&b, .IO), "SEQ 3  Idle  PC 0  - -  wait")
	run_frame(b.ui, &b.rec, {}, 1600, 1600, panes)
	testing.expect_value(t, b.ui.io_top, 0)
	expect_row(t, pane_text(&b, .IO), "IRQ   line 0")
}

@(test)
io_pane_preserves_copper_and_blitter_run :: proc(t: ^testing.T) {
	path := fixture("video-inspect")
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, path) {
		return
	}
	reference: machine.Machine
	defer machine.destroy(&reference)
	if !open_image(t, &reference, path) {
		return
	}

	testing.expect_value(t, debugview.advance(&b.view, 534_000), debugview.Stop.Budget)
	debugview.pause(&b.view)
	at_pause := machine.inspect(&b.system)
	paused_device := slice.clone(b.system.devices)
	defer delete(paused_device)
	panes := default_panes(&b.view)
	run_frame(b.ui, &b.rec, {}, 1600, 1600, panes)
	rows := pane_text(&b, .IO)
	expect_row(t, rows, "COPPER scene  working on bank 1  effective bad entry 1")
	expect_row(t, rows, "COPPER display  working on bank 1  effective bank 1")
	expect_row(t, rows, "RASTER 640x480  req buffered  active buffered  front 1  pending 1  flips 1")
	expect_row(t, rows, "RASTER 1024x768  req direct  active buffered  front 0  pending 0  flips 0")
	expect_row(t, rows, "BLITTER busy  result 1")
	for label in ([4]string{"SEQ 0", "SEQ 1", "SEQ 2", "SEQ 3"}) {
		expect_row(t, rows, label)
	}
	run_frame(b.ui, &b.rec, {}, 1600, 1600, panes)
	testing.expect(t, slice.equal(rows, pane_text(&b, .IO)))
	testing.expect(t, slice.equal(paused_device, b.system.devices))
	testing.expect(t, at_pause == machine.inspect(&b.system))
	video := machine.inspect_video(&b.system)
	testing.expect_value(t, video.blitter.edges, u32(311_072))
	testing.expect(t, video.blitter.remaining > 310_000 && video.blitter.remaining < video.blitter.edges)

	testing.expect_value(t, debugview.step(&b.view, 1), debugview.Stop.None)
	debugview.resume(&b.view)
	end :: 1_066_667
	remaining := end - u32(machine.inspect(&b.system).clocks)
	testing.expect_value(t, debugview.advance(&b.view, remaining), debugview.Stop.Budget)
	_, reason := machine.run_until(&reference, end)
	testing.expect_value(t, reason, machine.Stop_Reason.Budget)
	testing.expect(t, machine.inspect(&b.system) == machine.inspect(&reference))
	testing.expect(t, slice.equal(b.system.devices, reference.devices))
	testing.expect(t, slice.equal(b.system.ram, reference.ram))
	testing.expect_value(t, machine.inspect_video(&b.system).raster_640.flips, u32(2))

	debugged_rgb := make([]byte, machine.RGB_BYTES)
	plain_rgb := make([]byte, machine.RGB_BYTES)
	defer delete(debugged_rgb)
	defer delete(plain_rgb)
	testing.expect(t, machine.frame_rgb(&b.system, debugged_rgb))
	testing.expect(t, machine.frame_rgb(&reference, plain_rgb))
	testing.expect(t, slice.equal(debugged_rgb, plain_rgb))
	color := [3]byte{0x52, 0x94, 0xd6}
	testing.expect(t, slice.equal(debugged_rgb[:3], color[:]))
}

@(test)
pane_v2_has_timeline :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, "build/graphics-v2-fill.c32n", config = machine.V2_MIN_CONFIG) {
		return
	}
	testing.expect_value(t, debugview.advance(&b.view, 1_066_667), debugview.Stop.Budget)
	debugview.pause(&b.view)
	run_frame(b.ui, &b.rec, {}, 1600, 1600, default_panes(&b.view))
	rows := pane_text(&b, .IO)
	first, last, bus := -1, -1, -1
	for line, row in rows {
		if strings.has_prefix(line, "TIME  ") {
			first = row if first < 0 else first
			last = row
		}
		if strings.has_prefix(line, "BUS") {
			bus = row
		}
	}
	testing.expect(t, first > 0 && strings.has_prefix(rows[first - 1], "UPLOAD"))
	testing.expect(t, last + 1 == bus)
	expect_row(t, rows, "TIME  C 4262  base 64  commands ")
	expect_row(t, rows, "TIME  top #1 FILL @0 band -  97 edges  2%")
}

@(test)
pane_timeline_neutral :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, "build/graphics-v2-fill.c32n", config = machine.V2_MIN_CONFIG) {
		return
	}
	testing.expect_value(t, debugview.advance(&b.view, 1_066_667), debugview.Stop.Budget)
	debugview.pause(&b.view)
	before := slice.clone(b.system.devices)
	defer delete(before)
	for _ in 0 ..< 60 {
		run_frame(b.ui, &b.rec, {}, 1600, 1600, default_panes(&b.view))
		free_all(context.temp_allocator)
	}
	testing.expect(t, slice.equal(before, b.system.devices))
}

@(test)
pane_v1_has_no_timeline :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("push")) {
		return
	}
	debugview.pause(&b.view)
	run_frame(b.ui, &b.rec, {}, 1600, 1600, default_panes(&b.view))
	for line in pane_text(&b, .IO) {
		testing.expect(t, !strings.has_prefix(line, "TIME  "))
	}
}

@(test)
timeline_lines_exact :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	system: machine.Machine
	if !testing.expect(t, machine.init(&system, config = machine.V2_MIN_CONFIG)) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	zero, _ := debugview.gfx_timeline_brief(&v)
	lines, count := gfx2_timeline_lines(zero)
	testing.expect_value(t, count, 2)
	testing.expect_value(t, lines[0], "TIME  C 4161  base 64  commands 1  memory 4096+0  events 4")
	testing.expect(t, strings.has_prefix(lines[1], "TIME  top #1 END @0 band -  1 edges"), lines[1])

	// A hand-built brief: the cursor in each kind of event.
	frame := machine.Gfx_Timeline_Event{0, 64, 0, 0, 0, 0xFFFF_FFFF, 0, 0}
	latency := machine.Gfx_Timeline_Event{161, 4096, 3, 0, 0, 0xFFFF_FFFF, 0, 0}
	transfer := machine.Gfx_Timeline_Event{4257, 5, 4, 0, 0, 0xFFFF_FFFF, 0, 0}
	cases := [?]struct {
		event:   machine.Gfx_Timeline_Event,
		ordinal: int,
		cursor:  u32,
		line:    string,
	}{
		{frame, 0, 10, "TIME  now 10/4262 (modelled)  #0 FRAME_BASE @- band - +10"},
		{latency, 2, 200, "TIME  now 200/4262 (modelled)  #2 MEM_LATENCY @- band - +39"},
		{transfer, 3, 4259, "TIME  now 4259/4262 (modelled)  #3 MEM_TRANSFER @- band - +2"},
	}
	for c in cases {
		b := debugview.Gfx_Timeline_Brief{}
		b.summary.cost, b.summary.cursor = 4262, c.cursor
		b.now, b.now_ordinal = c.event, c.ordinal
		got, n := gfx2_timeline_lines(b)
		testing.expect_value(t, n, 2)
		testing.expect_value(t, got[1], c.line)
	}
}

@(test)
timeline_now_line_exact :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, "build/graphics-v2-fill.c32n", config = machine.V2_MIN_CONFIG) {
		return
	}
	for _ in 0 ..< 600_000 {
		state, _ := machine.inspect_gfx2(&b.system)
		if state.frame_state == 1 && state.frame_remaining <= 4262 - 100 {
			break
		}
		machine.run_clocks(&b.system, 1)
	}
	brief, _ := debugview.gfx_timeline_brief(&b.view)
	lines, count := gfx2_timeline_lines(brief)
	testing.expect_value(t, count, 4)
	testing.expect_value(t, lines[1], "TIME  now 100/4262 (modelled)  #1 FILL @0 band - +36")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later

@(test)
pane_v2_lines :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, "build/graphics-v2-fill.c32n", config = machine.V2_MIN_CONFIG) {
		return
	}
	testing.expect_value(t, debugview.advance(&b.view, 1_066_667), debugview.Stop.Budget)
	debugview.pause(&b.view)
	before := slice.clone(b.system.devices)
	defer delete(before)
	run_frame(b.ui, &b.rec, {}, 1600, 1600, default_panes(&b.view))
	rows := pane_text(&b, .IO)
	expect_row(t, rows, "GFX2  frame idle  commit none  STOP ONCE  started 1  published 1")
	expect_row(t, rows, "GFX2  cost ")
	expect_row(t, rows, "PAGES raster 000C0000 front 1  scene 00180000 front 0  640x480")
	expect_row(t, rows, "UPLOAD idle  level 0  left 0  refused 0")
	expect_row(t, rows, "BUS   contract 9")
	expect_row(t, rows, "COPPER display")
	for line in rows {
		testing.expect(t, !strings.has_prefix(line, "BLITTER") && !strings.has_prefix(line, "RASTER"))
		testing.expect(t, !strings.has_prefix(line, "COPPER scene"))
		testing.expect(t, !strings.contains(line, "render ") && !strings.contains(line, "sprites "))
	}
	testing.expect(t, slice.equal(before, b.system.devices))
}

@(test)
pane_v1_has_bus_line :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("push")) {
		return
	}
	debugview.pause(&b.view)
	run_frame(b.ui, &b.rec, {}, 1600, 1600, default_panes(&b.view))
	rows := pane_text(&b, .IO)
	expect_row(t, rows, "BUS   contract 8  refresh age 0  edges 0  stalls 0")
	expect_row(t, rows, "BLITTER")
}
