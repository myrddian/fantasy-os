package desktop

import "core:fmt"
import "core:os"
import "cons32:simulator/debugui"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

// The debugger session (docs/adr/0014-host-debugger.md): whether the debug window is open, the
// view it drives and its user interface. The window and the view exist only while it is open, so
// with it closed the desktop runs exactly as it does without a debugger. The Ui lives as long as
// the desktop, so the layout and the command line survive closing and opening the window.
//
// Test hook: with CONS32_DEBUG_SMOKE set to a non-empty value, the debugger opens before the first
// frame, renders one frame, reports it on standard error and closes (tests/integration/desktop.sh).
SMOKE_VARIABLE :: "CONS32_DEBUG_SMOKE"

Debugger :: struct {
	enabled:    bool, // F12 opens it; false under --once, where F12 stays an ordinary key
	open:       bool,
	toggle:     bool, // F12 or the debug window's close button asked to open or close it
	smoke:      bool, // the test hook: close after one rendered frame
	window:     Debug_Window,
	view:       debugview.Debug_View,
	ui:         ^debugui.Ui, // allocated, because the Ui must not move (debugui/lines.odin)
	input:      Debug_Input,
	fps_tick:   u32, // the start of the second whose frames are being counted
	frames:     int,
	guest_keys: Guest_Keys, // what the guest holds, released when the debugger opens (input.odin)
}

debugger_init :: proc(d: ^Debugger, enabled: bool) {
	d^ = {enabled = enabled, ui = new(debugui.Ui)}
	debugui.ui_init(d.ui)
}

debugger_destroy :: proc(d: ^Debugger) {
	if d.open {
		debugger_close(d)
	}
	free(d.ui)
	d^ = {}
}

// Opens the debugger as --debug and the test hook ask. --debug pauses before the first instruction.
debugger_start :: proc(d: ^Debugger, system: ^machine.Machine, options: Options) -> bool {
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
	d.view = debugview.make_view(system)
	d.open = true
	d.fps_tick, d.frames = sdl.GetTicks(), 0
	return true
}

// Closes the debug window. A pending step over or run to is dropped and the machine runs on, as
// it does without a debugger. The user's breakpoints stay in the machine for the next opening;
// with the window closed the desktop runs without them.
debugger_close :: proc(d: ^Debugger) {
	debugview.destroy(&d.view)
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

// Whether the debugger holds the machine: then no clocks advance, the audio is silent and the
// game window shows its last frame.
debugger_paused :: proc(d: ^Debugger) -> bool {
	return d.open && d.view.paused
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
