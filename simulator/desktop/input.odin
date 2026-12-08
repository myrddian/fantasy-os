/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:unicode/utf8"
import "cons32:simulator/debugui"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

Controllers :: [4]^sdl.GameController

// The latest axis motion event of each controller slot and axis, not yet queued, or 0.
Guest_Axes :: [4][sdl.GameControllerAxis.MAX]u32

// The scancodes the guest holds down. When the keyboard focus moves to the debug window, SDL sends
// their releases there, so the guest would see the keys stuck; release_guest_keys sends them.
Guest_Keys :: [sdl.NUM_SCANCODES]bool

// SDL_WINDOWEVENT_DISPLAY_CHANGED (SDL 2.0.18), which vendor:sdl2's WindowEventID does not name.
WINDOWEVENT_DISPLAY_CHANGED :: sdl.WindowEventID(18)

close_controllers :: proc(controllers: ^Controllers) {
	for controller in controllers {
		if controller != nil {
			sdl.GameControllerClose(controller)
		}
	}
}

controller_slot :: proc(controllers: ^Controllers, instance: sdl.JoystickID) -> (u32, bool) {
	for controller, slot in controllers {
		if controller != nil && sdl.JoystickInstanceID(sdl.GameControllerGetJoystick(controller)) == instance {
			return u32(slot), true
		}
	}
	return 0, false
}

// Forwards each code point of an SDL text input event as a type 7 character event. Malformed
// UTF-8, surrogates and values above 10FFFF are dropped, as the host rule in mmio-v2.md requires.
push_text :: proc(system: ^machine.Machine, text: ^[32]u8) {
	input := string(cstring(&text[0]))
	for index := 0; index < len(input); {
		rune_value, width := utf8.decode_rune_in_string(input[index:])
		index += width
		code := u32(rune_value)
		if (rune_value == utf8.RUNE_ERROR && width == 1) || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF) {
			continue
		}
		machine.push_input(system, 0x07000000 | code)
	}
}
poll_input :: proc(system: ^machine.Machine, controllers: ^Controllers, debugger: ^Debugger) -> bool {
	event: sdl.Event
	for sdl.PollEvent(&event) {
		if !handle_event(system, controllers, debugger, &event) {
			return false
		}
	}
	flush_coalesced(system, debugger)
	return true
}

// Queues the pointer motion and controller axis motion handle_event kept back, if any. A mouse
// can report 500 to 1,000 motions a second and an analog stick hundreds per axis, more than the
// guest drains while a task computes (kernel-v6, interrupt windows), and a full FIFO drops what
// follows, keys included. Both carry absolute values, so the motions of one poll, up to the next
// event of another kind, reach the FIFO as their last: the pointer's, then each slot's axes in
// order. Keys, buttons and other events are never merged, and none passes a motion before it.
flush_coalesced :: proc(system: ^machine.Machine, debugger: ^Debugger) {
	if debugger.guest_motion != 0 {
		machine.push_input(system, debugger.guest_motion)
		debugger.guest_motion = 0
	}
	for &axes in debugger.guest_axes {
		for &word in axes {
			if word != 0 {
				machine.push_input(system, word)
				word = 0
			}
		}
	}
}

// Keeps an axis motion back until flush_coalesced, replacing the last of the same slot and axis.
keep_axis :: proc(debugger: ^Debugger, slot: u32, axis: sdl.GameControllerAxis, value: i16) {
	if slot < len(debugger.guest_axes) && axis >= .LEFTX && axis < .MAX {
		debugger.guest_axes[slot][axis] = 0x05000000 | slot << 20 | u32(axis) << 16 | u32(u16(value))
	}
}

// Routes one event and returns false when the desktop should quit. F12 asks to open or close the
// debugger. While the debug window has focus (the event names it), its keys, text and mouse go to
// the debugger and none reaches the guest.
handle_event :: proc(
	system: ^machine.Machine,
	controllers: ^Controllers,
	debugger: ^Debugger,
	event: ^sdl.Event,
) -> bool {
	if event.type != .MOUSEMOTION && event.type != .CONTROLLERAXISMOTION {
		flush_coalesced(system, debugger)
	}
	#partial switch event.type {
	case .QUIT:
		return false
	case .WINDOWEVENT:
		return window_event(system, debugger, event.window)
	case .KEYDOWN, .KEYUP:
		if debugger.enabled && event.key.keysym.scancode == .F12 {
			if event.type == .KEYDOWN && event.key.repeat == 0 {
				debugger.toggle = !debugger.toggle
			}
		} else if in_debugger(debugger, event.key.windowID) {
			debugger_key(debugger, event.key)
		} else if event.key.repeat == 0 {
			guest_key(system, &debugger.guest_keys, event.key)
		}
	case .TEXTINPUT:
		if in_debugger(debugger, event.text.windowID) {
			debug_input_text(&debugger.input, string(cstring(&event.text.text[0])))
		} else {
			push_text(system, &event.text.text)
		}
	case .MOUSEMOTION:
		mouse_event(system, debugger, event, event.motion.windowID)
	case .MOUSEBUTTONDOWN, .MOUSEBUTTONUP:
		mouse_event(system, debugger, event, event.button.windowID)
	case .MOUSEWHEEL:
		mouse_event(system, debugger, event, event.wheel.windowID)
	case:
		controller_event(system, controllers, debugger, event)
	}
	return true
}

@(private = "file")
in_debugger :: proc(debugger: ^Debugger, window: u32) -> bool {
	return debugger.open && window == debugger.window.id
}

// Closing the debug window closes the debugger. Closing the game window quits, which SDL does not
// report as QUIT while the debug window is still open. A window losing the keyboard focus drops
// what it holds: the guest gets the releases of its keys. A debug window that changes size or
// display works out its pixels per point again.
@(private = "file")
window_event :: proc(system: ^machine.Machine, debugger: ^Debugger, event: sdl.WindowEvent) -> bool {
	debug := in_debugger(debugger, event.windowID)
	#partial switch event.event {
	case .CLOSE:
		if !debug {
			return false
		}
		debugger.toggle = true
	case .FOCUS_LOST:
		if debug {
			debug_input_release(&debugger.input)
		} else {
			release_guest_keys(system, &debugger.guest_keys)
		}
	case .SIZE_CHANGED, WINDOWEVENT_DISPLAY_CHANGED:
		if debug {
			debug_window_rescale(&debugger.window)
		}
	}
	return true
}

// With the debug window focused, F5 runs or continues, Shift+F5 pauses, F10 steps over and F11
// steps one instruction, as the command line's commands do. Every other key is the command line's.
@(private = "file")
debugger_key :: proc(debugger: ^Debugger, key: sdl.KeyboardEvent) {
	command := ""
	if key.type == .KEYDOWN {
		#partial switch key.keysym.scancode {
		case .F5:
			if key.repeat == 0 {
				command = "pause" if key.keysym.mod & sdl.KMOD_SHIFT != {} else "run"
			}
		case .F10:
			// A held F10 would start a new step over before the pending one finishes.
			if key.repeat == 0 || !debugview.pending(&debugger.view) {
				command = "over"
			}
		case .F11:
			command = "step"
		case:
			debug_input_key(&debugger.input, key)
			return
		}
	}
	if command != "" {
		debugui.set_result(debugger.ui, debugui.execute(&debugger.view, debugger.ui, command))
	} else if key.type == .KEYUP {
		debug_input_key(&debugger.input, key)
	}
}

@(private = "file")
guest_key :: proc(system: ^machine.Machine, held: ^Guest_Keys, key: sdl.KeyboardEvent) {
	pressed := key.type == .KEYDOWN
	if int(key.keysym.scancode) < len(held) {
		held[key.keysym.scancode] = pressed
	}
	machine.push_key(system, u32(key.keysym.scancode), pressed)
	if pressed && key.keysym.scancode == .C && key.keysym.mod & sdl.KMOD_CTRL != {} {
		machine.push_input(system, machine.CHARACTER_EVENT | 3)
	}
}

// Sends the guest a release for every key it holds, and forgets them.
release_guest_keys :: proc(system: ^machine.Machine, held: ^Guest_Keys) {
	for &down, scancode in held {
		if down {
			machine.push_key(system, u32(scancode), false)
			down = false
		}
	}
}

@(private = "file")
mouse_event :: proc(system: ^machine.Machine, debugger: ^Debugger, event: ^sdl.Event, window: u32) {
	if in_debugger(debugger, window) {
		debug_input_mouse(&debugger.input, event)
		return
	}
	#partial switch event.type {
	case .MOUSEMOTION:
		width, height := machine.frame_size(system)
		x := u32(clamp(event.motion.x, 0, i32(width - 1)))
		y := u32(clamp(event.motion.y, 0, i32(height - 1)))
		debugger.guest_motion = 0x02000000 | y << 10 | x // queued by flush_coalesced
	case .MOUSEBUTTONDOWN, .MOUSEBUTTONUP:
		pressed := u32(event.type == .MOUSEBUTTONDOWN)
		machine.push_input(system, 0x03000000 | pressed << 16 | u32(event.button.button))
	}
}

@(private = "file")
controller_event :: proc(
	system: ^machine.Machine,
	controllers: ^Controllers,
	debugger: ^Debugger,
	event: ^sdl.Event,
) {
	#partial switch event.type {
	case .CONTROLLERDEVICEADDED:
		for &controller, slot in controllers {
			if controller == nil {
				controller = sdl.GameControllerOpen(event.cdevice.which)
				if controller != nil {
					machine.push_input(system, 0x06000001 | u32(slot) << 20)
				}
				break
			}
		}
	case .CONTROLLERDEVICEREMOVED:
		slot, found := controller_slot(controllers, sdl.JoystickID(event.cdevice.which))
		if found {
			sdl.GameControllerClose(controllers[slot])
			controllers[slot] = nil
			machine.push_input(system, 0x06000000 | slot << 20)
		}
	case .CONTROLLERBUTTONDOWN, .CONTROLLERBUTTONUP:
		slot, found := controller_slot(controllers, event.cbutton.which)
		if found {
			pressed := u32(event.type == .CONTROLLERBUTTONDOWN)
			machine.push_input(system, 0x04000000 | slot << 20 | pressed << 16 | u32(event.cbutton.button))
		}
	case .CONTROLLERAXISMOTION:
		slot, found := controller_slot(controllers, event.caxis.which)
		if found {
			keep_axis(debugger, slot, sdl.GameControllerAxis(event.caxis.axis), event.caxis.value)
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
