/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "cons32:simulator/debugui"
import sdl "vendor:sdl2"

// The debug window's input, gathered from SDL events between frames. held is what is down now.
// pressed keeps what went down since the last frame, so a press and release between two frames
// still shows for one frame. Repeats of a held Backspace, Return or Escape arrive as text, as
// debugui/edit_keys.odin requires.
Debug_Input :: struct {
	held, pressed:                  bit_set[debugui.Key],
	buttons_held, buttons_pressed: bit_set[debugui.Button],
	mouse_x, mouse_y:               int,
	wheel:                          int,
	text:                           [debugui.MAX_TEXT_PER_FRAME]byte,
	text_length:                    int,
}

// The frame's debugui.Input. Its text borrows input's buffer until debug_input_next.
debug_frame_input :: proc(input: ^Debug_Input) -> debugui.Input {
	return {
		mouse_x = input.mouse_x,
		mouse_y = input.mouse_y,
		buttons = input.buttons_held + input.buttons_pressed,
		wheel = input.wheel,
		text = string(input.text[:input.text_length]),
		keys = input.held + input.pressed,
	}
}

// Starts gathering the next frame's input. Held keys and buttons stay held.
debug_input_next :: proc(input: ^Debug_Input) {
	input.pressed, input.buttons_pressed = {}, {}
	input.wheel, input.text_length = 0, 0
}

// Drops every held key and button, as when the window loses focus and their releases go elsewhere.
debug_input_release :: proc(input: ^Debug_Input) {
	input.held, input.buttons_held = {}, {}
}

debug_input_text :: proc(input: ^Debug_Input, text: string) {
	count := copy(input.text[input.text_length:], text)
	input.text_length += count
}

debug_input_key :: proc(input: ^Debug_Input, event: sdl.KeyboardEvent) {
	key, known := debug_key(event.keysym.scancode)
	switch {
	case !known:
	case event.type == .KEYUP:
		input.held -= {key}
	case event.repeat == 0:
		input.held += {key}
		input.pressed += {key}
	case key == .Backspace:
		debug_input_text(input, "\b")
	case key == .Return:
		debug_input_text(input, "\r")
	case key == .Escape:
		debug_input_text(input, "\x1b")
	}
}

debug_input_mouse :: proc(input: ^Debug_Input, event: ^sdl.Event) {
	#partial switch event.type {
	case .MOUSEMOTION:
		input.mouse_x, input.mouse_y = int(event.motion.x), int(event.motion.y)
	case .MOUSEBUTTONDOWN, .MOUSEBUTTONUP:
		button: debugui.Button
		switch event.button.button {
		case sdl.BUTTON_LEFT:
			button = .Left
		case sdl.BUTTON_MIDDLE:
			button = .Middle
		case sdl.BUTTON_RIGHT:
			button = .Right
		case:
			return
		}
		input.mouse_x, input.mouse_y = int(event.button.x), int(event.button.y)
		if event.type == .MOUSEBUTTONDOWN {
			input.buttons_held += {button}
			input.buttons_pressed += {button}
		} else {
			input.buttons_held -= {button}
		}
	case .MOUSEWHEEL:
		flipped := event.wheel.direction == u32(sdl.MouseWheelDirection.FLIPPED)
		input.wheel += int(-event.wheel.y if flipped else event.wheel.y)
	}
}

@(private = "file")
debug_key :: proc(scancode: sdl.Scancode) -> (debugui.Key, bool) {
	#partial switch scancode {
	case .LSHIFT, .RSHIFT:
		return .Shift, true
	case .LCTRL, .RCTRL:
		return .Ctrl, true
	case .LALT, .RALT:
		return .Alt, true
	case .BACKSPACE:
		return .Backspace, true
	case .DELETE:
		return .Delete, true
	case .RETURN, .KP_ENTER:
		return .Return, true
	case .LEFT:
		return .Left, true
	case .RIGHT:
		return .Right, true
	case .HOME:
		return .Home, true
	case .END:
		return .End, true
	case .A:
		return .A, true
	case .X:
		return .X, true
	case .C:
		return .C, true
	case .V:
		return .V, true
	case .ESCAPE:
		return .Escape, true
	}
	return .Shift, false
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
