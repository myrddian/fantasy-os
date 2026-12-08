/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:fmt"
import "core:math/rand"
import "core:os"
import "cons32:simulator/debugui"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

// The debugger session owns the window and view. With attach enabled the desktop keeps the view
// alive independently of the window. The Ui keeps its layout and command line across openings.
//
// Test hook: with CONS32_DEBUG_SMOKE set to a non-empty value, the debugger opens before the first
// frame, renders one frame, reports it on standard error and closes (tests/integration/desktop.sh).
SMOKE_VARIABLE :: "CONS32_DEBUG_SMOKE"

Debugger :: struct {
	enabled:    bool, // F12 opens it; false under --once, where F12 stays an ordinary key
	attach:     bool,
	open:       bool,
	toggle:     bool, // F12 or the debug window's close button asked to open or close it
	smoke:      bool, // the test hook: close after one rendered frame
	sample_rng: rand.Default_Random_State, // repeatable positions for inspecting a running frame
	window:     Debug_Window,
	view:       debugview.Debug_View,
	ui:         ^debugui.Ui, // allocated, because the Ui must not move (debugui/lines.odin)
	input:      Debug_Input,
	fps_tick:   u32, // the start of the second whose frames are being counted
	frames:     int,
	guest_keys: Guest_Keys, // what the guest holds, released when the debugger opens (input.odin)
	guest_motion: u32, // the latest pointer motion for the guest, not yet queued, or 0 (input.odin)
	guest_axes: Guest_Axes, // the latest value of each controller axis, likewise
}

debugger_init :: proc(d: ^Debugger, enabled: bool) {
	d^ = {enabled = enabled, ui = new(debugui.Ui), sample_rng = rand.create(1)}
	debugui.ui_init(d.ui)
}

debugger_destroy :: proc(d: ^Debugger) {
	if d.open {
		debugger_close(d)
	}
	if d.attach {
		debugview.destroy(&d.view)
	}
	free(d.ui)
	d^ = {}
}

// Opens the debugger as --debug and the test hook ask. --debug pauses before the first instruction.
debugger_start :: proc(d: ^Debugger, system: ^machine.Machine, options: Options) -> bool {
	d.attach = options.listen != ""
	if d.attach {
		d.view = debugview.make_view(system)
	}
	smoke := os.get_env(SMOKE_VARIABLE, context.temp_allocator) != ""
	if !options.debug && !smoke {
		return true
	}
	if !debugger_open(d, system) {
		return false
	}
	d.smoke = smoke
	if options.debug {
		debugview.pause(&d.view)
	}
	return true
}

// Opens the debug window on a running machine; it keeps running until the user pauses it.
debugger_open :: proc(d: ^Debugger, system: ^machine.Machine) -> bool {
	release_guest_keys(system, &d.guest_keys)
	window, ok := debug_window_open()
	if !ok {
		return false
	}
	d.window, d.input = window, {}
	if !d.attach {
		d.view = debugview.make_view(system)
	}
	d.open = true
	d.fps_tick, d.frames = sdl.GetTicks(), 0
	return true
}

// With attach enabled the window hides and the shared view continues to drive the machine.
// Otherwise closing drops the pending target and the machine runs without debugger control.
debugger_close :: proc(d: ^Debugger) {
	if !d.attach {
		debugview.destroy(&d.view)
	}
	debug_window_close(&d.window)
	d.open, d.input = false, {}
}

// Acts on an F12 or a close button. A window that cannot open is reported and the desktop runs on.
debugger_toggle :: proc(d: ^Debugger, system: ^machine.Machine) {
	d.toggle = false
	if d.open {
		debugger_close(d)
	} else {
		debugger_open(d, system)
	}
}

debugger_active :: proc(d: ^Debugger) -> bool {
	return d.open || d.attach
}

// Service the debugger at a different point in each video frame. At vblank the native
// dispatcher can enter the scheduler IRQ just as Pause asks for its next instruction.
debugger_inspection_point :: proc(d: ^Debugger, system: ^machine.Machine) -> (halted: bool) {
	if !debugger_active(d) || d.view.paused {
		return false
	}
	remaining := machine.clocks_to_vblank(system)
	if remaining <= 1 {
		return false
	}
	clocks := 1 + rand.uint32_max(remaining - 1, rand.default_random_generator(&d.sample_rng))
	return advance_debugger(d, clocks) == .Halted
}

advance_debugger :: proc(d: ^Debugger, clocks: u32) -> debugview.Stop {
	stop := debugview.advance(&d.view, clocks)
	if d.open && stop != .Budget && stop != .Paused {
		debugui.report_stop(d.ui, &d.view, stop)
	}
	return stop
}

// Whether the debugger holds the machine: then no clocks advance, the audio is silent and the
// game window shows its last frame.
debugger_paused :: proc(d: ^Debugger) -> bool {
	return debugger_active(d) && d.view.paused
}

// Draws one frame of the debug window from the input gathered since the last one.
debugger_frame :: proc(d: ^Debugger) {
	width, height := debug_window_size(&d.window)
	d.frames += 1
	if now := sdl.GetTicks(); now - d.fps_tick >= 1000 {
		debugui.set_fps(d.ui, d.frames * 1000 / int(now - d.fps_tick))
		d.fps_tick, d.frames = now, 0
	}
	input := debug_frame_input(&d.input)
	debugui.ui_frame(d.ui, input, width, height, debugui.default_panes(&d.view), debug_draw(&d.window))
	sdl.RenderPresent(d.window.renderer)
	debug_input_next(&d.input)
	free_all(context.temp_allocator)
	if d.smoke {
		fmt.eprintfln("debug window: rendered %d x %d", width, height)
		d.smoke = false
		d.toggle = true
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
