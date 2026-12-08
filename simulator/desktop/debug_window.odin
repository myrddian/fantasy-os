/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "cons32:simulator/debugui"
import sdl "vendor:sdl2"

// The debug window's SDL side (docs/adr/0014-host-debugger.md): the window and its renderer, the
// 8 x 16 font as a texture and the Draw that debugui renders through. debug_input.odin turns SDL
// events into the held-state debugui.Input. debugui itself never calls SDL.
//
// High DPI: the font is drawn 1:1 in window points. On a display with more pixels than points the
// renderer scales by the whole number of pixels per point (debug_scale), and the font texture
// samples its nearest texel, so every glyph pixel is a sharp square of device pixels. Layout, clip
// rectangles and mouse positions stay in points.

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
	scale:    int, // device pixels per window point, a whole number (debug_scale)
}

debug_window_open :: proc() -> (Debug_Window, bool) {
	w: Debug_Window
	w.window = sdl.CreateWindow(DEBUG_TITLE, sdl.WINDOWPOS_CENTERED, sdl.WINDOWPOS_CENTERED,
		DEBUG_WIDTH, DEBUG_HEIGHT, sdl.WINDOW_RESIZABLE | sdl.WINDOW_ALLOW_HIGHDPI)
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
	debug_window_rescale(&w)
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

// Device pixels per point for a renderer output of output_w x output_h pixels in a window of
// window_w x window_h points: the whole number that fits both ways, and at least 1.
debug_scale :: proc(output_w, output_h, window_w, window_h: int) -> int {
	if window_w <= 0 || window_h <= 0 {
		return 1
	}
	return max(1, min(output_w / window_w, output_h / window_h))
}

// Sets the renderer's scale from the window's current pixels per point. Call it after the renderer
// is created and whenever the window's size or display changes.
debug_window_rescale :: proc(w: ^Debug_Window) {
	output_w, output_h: i32
	if sdl.GetRendererOutputSize(w.renderer, &output_w, &output_h) != 0 {
		output_w, output_h = 0, 0
	}
	window_w, window_h := debug_window_size(w)
	w.scale = debug_scale(int(output_w), int(output_h), window_w, window_h)
	sdl.RenderSetScale(w.renderer, f32(w.scale), f32(w.scale))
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
	   sdl.SetTextureBlendMode(texture, .BLEND) != 0 ||
	   sdl.SetTextureScaleMode(texture, .Nearest) != 0 {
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
