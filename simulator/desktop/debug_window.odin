package desktop

import "cons32:simulator/debugui"
import sdl "vendor:sdl2"

// The debug window's SDL side (docs/adr/0014-host-debugger.md): the window and its renderer, the
// 8 x 16 font as a texture, the Draw that debugui renders through, and SDL events turned into the
// held-state debugui.Input. debugui itself never calls SDL.

DEBUG_TITLE :: "CONS-32 Debugger"
DEBUG_WIDTH :: 1600
DEBUG_HEIGHT :: 1000
DEBUG_MIN_WIDTH :: 640
DEBUG_MIN_HEIGHT :: 400

// 256 glyphs of 16 rows, one byte per row with bit 7 leftmost (tools/fontgen --bin).
FONT :: #load("../../build/font8x16.bin")
GLYPH_W :: debugui.CELL_W
GLYPH_H :: debugui.CELL_H
FONT_COLUMNS :: 16 // glyphs per texture row

Debug_Window :: struct {
	window:   ^sdl.Window,
	renderer: ^sdl.Renderer,
	font:     ^sdl.Texture, // white glyphs on transparent, tinted black or white per text call
	id:       u32, // the SDL window id that events name
}

debug_window_open :: proc() -> (Debug_Window, bool) {
	w: Debug_Window
	w.window = sdl.CreateWindow(DEBUG_TITLE, sdl.WINDOWPOS_CENTERED, sdl.WINDOWPOS_CENTERED,
		DEBUG_WIDTH, DEBUG_HEIGHT, sdl.WINDOW_RESIZABLE)
	if w.window == nil {
		return {}, sdl_error("Could not open the debug window")
	}
	sdl.SetWindowMinimumSize(w.window, DEBUG_MIN_WIDTH, DEBUG_MIN_HEIGHT)
	w.id = sdl.GetWindowID(w.window)
	w.renderer = sdl.CreateRenderer(w.window, -1, {})
	if w.renderer == nil {
		debug_window_close(&w)
		return {}, sdl_error("Could not create the debug renderer")
	}
	w.font = font_texture(w.renderer)
	if w.font == nil {
		debug_window_close(&w)
		return {}, sdl_error("Could not create the debug font")
	}
	return w, true
}

debug_window_close :: proc(w: ^Debug_Window) {
	if w.font != nil {
		sdl.DestroyTexture(w.font)
	}
	if w.renderer != nil {
		sdl.DestroyRenderer(w.renderer)
	}
	if w.window != nil {
		sdl.DestroyWindow(w.window)
	}
	w^ = {}
}

debug_window_size :: proc(w: ^Debug_Window) -> (int, int) {
	width, height: i32
	sdl.GetWindowSize(w.window, &width, &height)
	return int(width), int(height)
}

@(private = "file")
font_texture :: proc(renderer: ^sdl.Renderer) -> ^sdl.Texture {
	font := FONT
	if len(font) != 256 * GLYPH_H {
		return nil
	}
	texture_w, texture_h := FONT_COLUMNS * GLYPH_W, 256 / FONT_COLUMNS * GLYPH_H
	pixels := make([]u32, texture_w * texture_h)
	defer delete(pixels)
	for glyph in 0 ..< 256 {
		left := glyph % FONT_COLUMNS * GLYPH_W
		top := glyph / FONT_COLUMNS * GLYPH_H
		for row in 0 ..< GLYPH_H {
			bits := font[glyph * GLYPH_H + row]
			for column in 0 ..< GLYPH_W {
				set := bits & (0x80 >> uint(column)) != 0
				pixels[(top + row) * texture_w + left + column] = 0xFFFFFFFF if set else 0x00FFFFFF
			}
		}
	}
	texture := sdl.CreateTexture(renderer, .ARGB8888, .STATIC, i32(texture_w), i32(texture_h))
	if texture == nil {
		return nil
	}
	if sdl.UpdateTexture(texture, nil, &pixels[0], i32(4 * texture_w)) != 0 ||
	   sdl.SetTextureBlendMode(texture, .BLEND) != 0 {
		sdl.DestroyTexture(texture)
		return nil
	}
	return texture
}

// The Draw for one frame into w. Its procedures ignore SDL's errors: a failed call loses pixels
// of one frame, and the next frame draws everything again.
debug_draw :: proc(w: ^Debug_Window) -> debugui.Draw {
	return {text = window_text, rule = window_rule, fill = window_fill, clip = window_clip, data = w}
}

@(private = "file")
set_black :: proc(w: ^Debug_Window, black: bool) {
	level: u8 = 0 if black else 255
	sdl.SetRenderDrawColor(w.renderer, level, level, level, 255)
}

@(private = "file")
window_text :: proc(data: rawptr, x, y: int, s: string, inverse: bool) {
	w := (^Debug_Window)(data)
	set_black(w, inverse)
	cells := sdl.Rect{i32(x), i32(y), i32(len(s) * GLYPH_W), GLYPH_H}
	sdl.RenderFillRect(w.renderer, &cells)
	ink: u8 = 255 if inverse else 0
	sdl.SetTextureColorMod(w.font, ink, ink, ink)
	for index in 0 ..< len(s) {
		glyph := i32(s[index])
		if glyph == ' ' {
			continue
		}
		src := sdl.Rect{glyph % FONT_COLUMNS * GLYPH_W, glyph / FONT_COLUMNS * GLYPH_H, GLYPH_W, GLYPH_H}
		dst := sdl.Rect{i32(x + index * GLYPH_W), i32(y), GLYPH_W, GLYPH_H}
		sdl.RenderCopy(w.renderer, w.font, &src, &dst)
	}
}

@(private = "file")
window_rule :: proc(data: rawptr, x0, y0, x1, y1: int) {
	w := (^Debug_Window)(data)
	set_black(w, true)
	sdl.RenderDrawLine(w.renderer, i32(x0), i32(y0), i32(x1), i32(y1))
}

@(private = "file")
window_fill :: proc(data: rawptr, x, y, width, height: int, black: bool) {
	w := (^Debug_Window)(data)
	set_black(w, black)
	rect := sdl.Rect{i32(x), i32(y), i32(width), i32(height)}
	sdl.RenderFillRect(w.renderer, &rect)
}

@(private = "file")
window_clip :: proc(data: rawptr, x, y, width, height: int) {
	w := (^Debug_Window)(data)
	window_w, window_h := debug_window_size(w)
	switch {
	case x <= 0 && y <= 0 && x + width >= window_w && y + height >= window_h:
		sdl.RenderSetClipRect(w.renderer, nil)
	case width <= 0 || height <= 0:
		// SDL may read an empty rectangle as no clip at all, so clip to a pixel outside the window.
		outside := sdl.Rect{-2, -2, 1, 1}
		sdl.RenderSetClipRect(w.renderer, &outside)
	case:
		rect := sdl.Rect{i32(x), i32(y), i32(width), i32(height)}
		sdl.RenderSetClipRect(w.renderer, &rect)
	}
}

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
