/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:bytes"
import "core:testing"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

@(private = "file")
expect_display_size :: proc(t: ^testing.T, window: ^sdl.Window, renderer: ^sdl.Renderer, width, height: i32) {
	w, h: i32
	sdl.GetWindowSize(window, &w, &h)
	testing.expect_value(t, [2]i32{w, h}, [2]i32{width, height})
	testing.expect_value(t, sdl.GetRendererOutputSize(renderer, &w, &h), 0)
	testing.expect_value(t, [2]i32{w, h}, [2]i32{width, height})
}

@(test)
window_tracks_the_guest_raster :: proc(t: ^testing.T) {
	// The dummy video driver provides a window with one output pixel per window point.
	if !testing.expect(t, sdl.VideoInit("dummy") == 0) {
		return
	}
	defer sdl.VideoQuit()
	window := sdl.CreateWindow("Mode switch", 0, 0, 640, 480, sdl.WINDOW_RESIZABLE)
	if !testing.expect(t, window != nil) {
		return
	}
	defer sdl.DestroyWindow(window)
	renderer := sdl.CreateRenderer(window, -1, {.SOFTWARE})
	if !testing.expect(t, renderer != nil) {
		return
	}
	defer sdl.DestroyRenderer(renderer)
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !load_image(&system, "build/graphics-demo.c32n") {
		testing.fail_now(t, "could not load the 1024 x 768 graphics demo")
	}
	display := Display{window = window}
	defer if display.texture != nil {
		sdl.DestroyTexture(display.texture)
	}
	pixels := make([]byte, machine.MAX_RGB_BYTES)
	defer delete(pixels)

	testing.expect(t, present(&system, renderer, &display, pixels, false))
	expect_display_size(t, window, renderer, 640, 480)
	_, ok := machine.run_vblanks(&system, 180)
	testing.expect(t, ok && present(&system, renderer, &display, pixels, false))
	expect_display_size(t, window, renderer, 1024, 768)

	// Read the SDL output before swapping buffers. A framebuffer export alone misses downscaling.
	actual := make([]byte, 1024 * 768 * 3)
	defer delete(actual)
	testing.expect_value(t, sdl.RenderCopy(renderer, display.texture, nil, nil), 0)
	testing.expect_value(t, sdl.RenderReadPixels(renderer, nil, u32(sdl.PixelFormatEnum.RGB24),
		&actual[0], 1024 * 3), 0)
	testing.expect(t, bytes.equal(actual, pixels[:len(actual)]))

	sdl.SetWindowSize(window, 800, 600)
	testing.expect(t, present(&system, renderer, &display, pixels, false))
	expect_display_size(t, window, renderer, 800, 600)
	testing.expect(t, machine.reset(&system) && present(&system, renderer, &display, pixels, false))
	expect_display_size(t, window, renderer, 640, 480)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later

// The unchanged presentation path shows published V2 state only (Stage 6 ruling N8): pixel (4, 5)
// of the fill fixture is the clear colour until the frame publishes, then the FILL colour.
@(test)
desktop_v2_texture :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system, config = machine.V2_MIN_CONFIG)) {
		return
	}
	defer machine.destroy(&system)
	if !load_image(&system, "build/graphics-v2-fill.c32n") {
		testing.fail_now(t, "could not load build/graphics-v2-fill.c32n")
	}
	pixels := make([]byte, machine.MAX_RGB_BYTES)
	defer delete(pixels)
	pixel := 3 * (5 * 1024 + 4)

	_, ok := machine.run_vblanks(&system, 1)
	testing.expect(t, ok && machine.frame_rgb(&system, pixels))
	testing.expect_value(t, [3]byte{pixels[pixel], pixels[pixel + 1], pixels[pixel + 2]}, [3]byte{0x10, 0x18, 0x20})
	_, ok = machine.run_vblanks(&system, 3)
	testing.expect(t, ok && machine.frame_rgb(&system, pixels))
	testing.expect_value(t, [3]byte{pixels[pixel], pixels[pixel + 1], pixels[pixel + 2]}, [3]byte{0x32, 0x82, 0xb8})
}
