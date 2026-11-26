package desktop

import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

// The event adapter's focus routing (Review Focus 5): while the debug window has focus, keys and
// text go to debugui.Input and never to the guest. No SDL window is needed: the events name a
// window id, and the debugger is marked open on a fake one.

GAME_WINDOW :: 1
DEBUG_WINDOW :: 2

@(private = "file")
open_fake_debugger :: proc(d: ^Debugger, system: ^machine.Machine) {
	debugger_init(d, true)
	d.open = true
	d.window.id = DEBUG_WINDOW
	d.view = debugview.make_view(system)
}

@(private = "file")
key_event :: proc(window: u32, scancode: sdl.Scancode, down: bool, repeat: u8 = 0) -> sdl.Event {
	event: sdl.Event
	event.key.type = .KEYDOWN if down else .KEYUP
	event.key.windowID = window
	event.key.repeat = repeat
	event.key.keysym.scancode = scancode
	return event
}

@(private = "file")
text_event :: proc(window: u32, text: string) -> sdl.Event {
	event: sdl.Event
	event.text.type = .TEXTINPUT
	event.text.windowID = window
	copy(event.text.text[:len(event.text.text) - 1], text)
	return event
}

@(test)
debug_focus_keeps_keys_from_guest :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	d: Debugger
	open_fake_debugger(&d, &system)
	defer debugger_destroy(&d)
	controllers: Controllers

	events := [?]sdl.Event {
		key_event(DEBUG_WINDOW, .A, true),
		key_event(DEBUG_WINDOW, .RETURN, true),
		key_event(DEBUG_WINDOW, .BACKSPACE, true),
		key_event(DEBUG_WINDOW, .BACKSPACE, true, 1),
		text_event(DEBUG_WINDOW, "x"),
		key_event(DEBUG_WINDOW, .F11, true),
	}
	for &event in events {
		testing.expect(t, handle_event(&system, &controllers, &d, &event))
	}
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY)

	in_ := debug_frame_input(&d.input)
	testing.expect(t, in_.keys >= {.A, .Return, .Backspace})
	testing.expect_value(t, in_.text, "\bx") // the held repeat comes as text, the press as an edge
	testing.expect(t, d.view.paused) // F11 stepped

	// The key goes up while the debug window still has focus: the next frame drops it.
	release := key_event(DEBUG_WINDOW, .A, false)
	handle_event(&system, &controllers, &d, &release)
	debug_input_next(&d.input)
	in_ = debug_frame_input(&d.input)
	testing.expect(t, .A not_in in_.keys)
	testing.expect(t, .Return in in_.keys)
	testing.expect_value(t, in_.text, "")
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY)
}

@(test)
game_focus_still_reaches_guest :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	d: Debugger
	open_fake_debugger(&d, &system)
	defer debugger_destroy(&d)
	controllers: Controllers

	press := key_event(GAME_WINDOW, .A, true)
	typed := text_event(GAME_WINDOW, "a")
	handle_event(&system, &controllers, &d, &press)
	handle_event(&system, &controllers, &d, &typed)
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - 2)
	testing.expect(t, debug_frame_input(&d.input).keys == {})
}

@(test)
f12_toggles_and_never_reaches_guest :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	d: Debugger
	debugger_init(&d, true)
	defer debugger_destroy(&d)
	controllers: Controllers

	press := key_event(GAME_WINDOW, .F12, true)
	release := key_event(GAME_WINDOW, .F12, false)
	handle_event(&system, &controllers, &d, &press)
	handle_event(&system, &controllers, &d, &release)
	testing.expect(t, d.toggle)
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY)

	// Under --once the debugger is unavailable and F12 is an ordinary key, as before.
	once: Debugger
	debugger_init(&once, false)
	defer debugger_destroy(&once)
	handle_event(&system, &controllers, &once, &press)
	testing.expect(t, !once.toggle)
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - 1)
}
