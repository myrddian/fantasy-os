package debugui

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
	expect_row(t, io, "DISK  busy read  LBA 23  32 clocks left")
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
	expect_row(t, pane_text(&b, .IO), "PCM play 00  synth gate 00")
	bench_frame(&b)
	testing.expect_value(t, b.ui.io_top, 0)
	expect_row(t, pane_text(&b, .IO), "IRQ   line 0")
}
