package desktop

import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// The run loop's frame with the debugger open (main.odin, advance_frame): why a running machine
// stopped goes to the command row, and a frame that only uses its budget says nothing.

@(test)
a_stop_while_running_is_reported :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !load_image(&system, "build/debugview/calls.c32n") {
		testing.fail_now(t, "build/debugview/calls.c32n did not load")
	}
	d: Debugger
	open_fake_debugger(&d, &system)
	defer debugger_destroy(&d)
	defer free_all(context.temp_allocator)
	frame_clock, remaining: u32

	testing.expect(t, debugview.set_breakpoint(&d.view, 0x14))
	_, ok := advance_frame(&system, &d, &frame_clock, &remaining)
	testing.expect(t, ok)
	testing.expect(t, d.view.paused, "the breakpoint paused the machine")
	testing.expect_value(t, result_text(&d), "breakpoint at 00000014")

	// Paused, a frame runs nothing and leaves the result. Over a CALL, the frame reaches the
	// target and says so.
	d.ui.cmd.result_length = 0
	advance_frame(&system, &d, &frame_clock, &remaining)
	testing.expect_value(t, result_text(&d), "")
	debugview.clear_breakpoint(&d.view, 0x14)
	for machine.inspect(&system).native.ir_address != 0x2C {
		debugview.step(&d.view, 1)
	}
	testing.expect_value(t, debugview.step_over(&d.view), debugview.Stop.Running)
	advance_frame(&system, &d, &frame_clock, &remaining)
	testing.expect_value(t, result_text(&d), "reached, PC 00000034")

	// Running on, the machine halts.
	debugview.resume(&d.view)
	_, ok = advance_frame(&system, &d, &frame_clock, &remaining)
	testing.expect(t, ok)
	testing.expect_value(t, result_text(&d), "halted at 00000010")
}

@(private = "file")
result_text :: proc(d: ^Debugger) -> string {
	return string(d.ui.cmd.result[:d.ui.cmd.result_length])
}

@(test)
closing_the_debug_window_keeps_an_attach_pause :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !load_image(&system, "build/debugview/calls.c32n") {
		testing.fail_now(t, "build/debugview/calls.c32n did not load")
	}

	d: Debugger
	debugger_init(&d, true)
	defer debugger_destroy(&d)
	d.attach = true
	d.view = debugview.make_view(&system)
	d.open = true
	debugview.pause(&d.view)
	clock := machine.inspect(&system).clocks
	debugger_close(&d)

	testing.expect(t, debugger_paused(&d))
	frame_clock, remaining: u32
	advance_frame(&system, &d, &frame_clock, &remaining)
	testing.expect_value(t, machine.inspect(&system).clocks, clock)
	testing.expect(t, debugview.set_breakpoint(&d.view, 0x14))
	debugview.resume(&d.view)
	advance_frame(&system, &d, &frame_clock, &remaining)
	testing.expect(t, debugger_paused(&d))
	testing.expect_value(t, machine.inspect(&system).native.ir_address, u32(0x14))
}
