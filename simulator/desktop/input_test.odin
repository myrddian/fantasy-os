/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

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

@(private)
open_fake_debugger :: proc(d: ^Debugger, system: ^machine.Machine) {
	debugger_init(d, true)
	d.open = true
	d.window.id = DEBUG_WINDOW
	d.view = debugview.make_view(system)
}

@(private)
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

@(private = "file")
window_event_of :: proc(window: u32, id: sdl.WindowEventID) -> sdl.Event {
	event: sdl.Event
	event.window.type = .WINDOWEVENT
	event.window.windowID = window
	event.window.event = id
	return event
}

// A key held in the game window when the focus moves to the debug window would stay down for the
// guest, because SDL sends its release to the debug window. The guest gets the release when the
// game window loses the focus, and when the debugger opens, once.
@(test)
guest_keys_are_released_when_the_focus_leaves :: proc(t: ^testing.T) {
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
	lost := window_event_of(GAME_WINDOW, .FOCUS_LOST)
	handle_event(&system, &controllers, &d, &press)
	testing.expect(t, d.guest_keys[sdl.Scancode.A])
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - 1)
	handle_event(&system, &controllers, &d, &lost)
	testing.expect(t, !d.guest_keys[sdl.Scancode.A])
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - 2) // the release
	handle_event(&system, &controllers, &d, &lost)
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - 2) // only once

	// The release that SDL then sends to the debug window stays there.
	release := key_event(DEBUG_WINDOW, .A, false)
	handle_event(&system, &controllers, &d, &release)
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - 2)

	// A key released in the game window is not released again, and the debugger opening releases
	// what is still held (debugger_open calls release_guest_keys).
	b_down, b_up := key_event(GAME_WINDOW, .B, true), key_event(GAME_WINDOW, .B, false)
	c_down := key_event(GAME_WINDOW, .C, true)
	handle_event(&system, &controllers, &d, &b_down)
	handle_event(&system, &controllers, &d, &b_up)
	handle_event(&system, &controllers, &d, &c_down)
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - 5)
	release_guest_keys(&system, &d.guest_keys)
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - 6)
	testing.expect(t, !d.guest_keys[sdl.Scancode.C])
}

// A held F10 repeats. While a step over is still pending, a repeat does not start another one.
@(test)
f10_repeats_wait_for_a_pending_step_over :: proc(t: ^testing.T) {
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
	controllers: Controllers

	step := key_event(DEBUG_WINDOW, .F11, true)
	for _ in 0..<2 {
		handle_event(&system, &controllers, &d, &step) // dispatch LIT, then CALL
	}
	if !testing.expect_value(t, machine.inspect(&system).native.ir_address, 0x02) {
		return
	}
	over := key_event(DEBUG_WINDOW, .F10, true)
	handle_event(&system, &controllers, &d, &over)
	if !testing.expect(t, debugview.pending(&d.view), "F10 steps over the CALL") {
		return
	}
	testing.expect_value(t, debugview.advance(&d.view, 1), debugview.Stop.Budget) // into the call
	target := d.view.target
	clock := machine.inspect(&system).clocks
	repeat := key_event(DEBUG_WINDOW, .F10, true, 1)
	handle_event(&system, &controllers, &d, &repeat)
	testing.expect(t, debugview.pending(&d.view) && d.view.target == target, "the repeat is ignored")
	testing.expect_value(t, machine.inspect(&system).clocks, clock)
}

@(private = "file")
motion_event :: proc(x, y: i32) -> sdl.Event {
	event: sdl.Event
	event.motion.type = .MOUSEMOTION
	event.motion.windowID = GAME_WINDOW
	event.motion.x = x
	event.motion.y = y
	return event
}

// A flood of pointer motions, far more than the FIFO holds, around Ctrl+F1 and the releases:
// each run of motions reaches the FIFO as its last, and every key edge arrives, in order.
@(test)
motion_flood_keeps_keys :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	d: Debugger
	debugger_init(&d, true)
	defer debugger_destroy(&d)
	controllers: Controllers

	flood :: proc(system: ^machine.Machine, controllers: ^Controllers, d: ^Debugger, y: i32) {
		for x in i32(0) ..< 300 {
			event := motion_event(x % 200, y)
			handle_event(system, controllers, d, &event)
		}
	}
	keys := [?]sdl.Event {
		key_event(GAME_WINDOW, .LCTRL, true),
		key_event(GAME_WINDOW, .F1, true),
		key_event(GAME_WINDOW, .F1, false),
		key_event(GAME_WINDOW, .LCTRL, false),
	}
	flood(&system, &controllers, &d, 1)
	handle_event(&system, &controllers, &d, &keys[0])
	handle_event(&system, &controllers, &d, &keys[1])
	flood(&system, &controllers, &d, 2)
	handle_event(&system, &controllers, &d, &keys[2])
	handle_event(&system, &controllers, &d, &keys[3])
	flood(&system, &controllers, &d, 3)
	flush_coalesced(&system, &d)

	motion :: proc(y: u32) -> u32 {return 0x02000000 | y << 10 | 99}
	key :: proc(scancode: sdl.Scancode, down: bool) -> u32 {
		return machine.KEY_EVENT | (machine.KEY_PRESSED if down else 0) | u32(scancode)
	}
	want := [?]u32 {
		motion(1), key(.LCTRL, true), key(.F1, true), motion(2), key(.F1, false),
		key(.LCTRL, false), motion(3),
	}
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - len(want))
	testing.expect_value(t, machine.read_register(&system, machine.INPUT_DROPPED_INDEX), 0)
	head := int(machine.read_register(&system, machine.INPUT_HEAD_INDEX))
	for word, i in want {
		got := machine.read_register(&system, machine.INPUT_FIFO_INDEX + (head + i) % machine.INPUT_CAPACITY)
		testing.expectf(t, got == word, "event %d is %x, not %x", i, got, word)
	}
}

// Axis motions keep only the latest value of each slot and axis until another kind of event, as
// pointer motions do, and a button between them is never merged.
@(test)
axis_flood_keeps_buttons :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	d: Debugger
	debugger_init(&d, true)
	defer debugger_destroy(&d)
	controllers: Controllers

	for v in i16(0) ..< 200 {
		keep_axis(&d, 1, .LEFTX, v)
		keep_axis(&d, 1, .RIGHTY, -v)
	}
	press := key_event(GAME_WINDOW, .A, true)
	handle_event(&system, &controllers, &d, &press)
	for v in i16(0) ..< 200 {
		keep_axis(&d, 1, .LEFTX, 7 + v)
	}
	flush_coalesced(&system, &d)

	axis :: proc(a: sdl.GameControllerAxis, v: i16) -> u32 {
		return 0x05000000 | 1 << 20 | u32(a) << 16 | u32(u16(v))
	}
	want := [?]u32 {
		axis(.LEFTX, 199), axis(.RIGHTY, -199), machine.KEY_EVENT | machine.KEY_PRESSED | u32(sdl.Scancode.A),
		axis(.LEFTX, 206),
	}
	testing.expect_value(t, machine.input_free(&system), machine.INPUT_CAPACITY - len(want))
	head := int(machine.read_register(&system, machine.INPUT_HEAD_INDEX))
	for word, i in want {
		got := machine.read_register(&system, machine.INPUT_FIFO_INDEX + (head + i) % machine.INPUT_CAPACITY)
		testing.expectf(t, got == word, "event %d is %x, not %x", i, got, word)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
