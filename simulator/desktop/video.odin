/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:fmt"
import "core:os"
import "cons32:simulator/hostfile"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

Display :: struct {
	window:        ^sdl.Window,
	texture:       ^sdl.Texture,
	width, height: int,
}

// Composes the machine's frame and shows it. A frozen display (the debugger has paused the machine)
// shows the last composed frame again, so stepping never shows a frame the guest has not finished.
present :: proc(
	system: ^machine.Machine,
	renderer: ^sdl.Renderer,
	display: ^Display,
	pixels: []byte,
	frozen: bool,
) -> bool {
	if !frozen || display.texture == nil {
		if !compose(system, renderer, display, pixels) {
			return false
		}
	}
	if sdl.RenderClear(renderer) != 0 || sdl.RenderCopy(renderer, display.texture, nil, nil) != 0 {
		return sdl_error("Could not present the framebuffer")
	}
	sdl.RenderPresent(renderer)
	return true
}

@(private = "file")
compose :: proc(system: ^machine.Machine, renderer: ^sdl.Renderer, display: ^Display, pixels: []byte) -> bool {
	width, height := machine.frame_size(system)
	if width != display.width || height != display.height {
		// The renderer scales its logical viewport into the host window. Resize both on a mode switch.
		flags := sdl.GetWindowFlags(display.window)
		if .MAXIMIZED not_in flags && .FULLSCREEN not_in flags {
			w, h: i32
			sdl.GetWindowSize(display.window, &w, &h)
			if w != i32(width) || h != i32(height) {
				sdl.SetWindowSize(display.window, i32(width), i32(height))
			}
		}
		if sdl.RenderSetLogicalSize(renderer, i32(width), i32(height)) != 0 {
			return sdl_error("Could not set the display size")
		}
		texture := sdl.CreateTexture(renderer, .RGB24, .STREAMING, i32(width), i32(height))
		if texture == nil {
			return sdl_error("Could not create a framebuffer texture")
		}
		if display.texture != nil {
			sdl.DestroyTexture(display.texture)
		}
		display.texture, display.width, display.height = texture, width, height
	}
	if !machine.frame_rgb(system, pixels[:3 * width * height]) {
		fmt.eprintln("Could not compose the framebuffer")
		return false
	}
	if sdl.UpdateTexture(display.texture, nil, &pixels[0], i32(3 * width)) != 0 {
		return sdl_error("Could not present the framebuffer")
	}
	return true
}

export_frame :: proc(path: string, display: Display, pixels: []byte) -> bool {
	if display.texture == nil {
		fmt.eprintln("No framebuffer was presented")
		return false
	}
	header := fmt.tprintf("P6\n%d %d\n255\n", display.width, display.height)
	data := pixels[:3 * display.width * display.height]
	err := hostfile.write_replace(path, transmute([]byte)header, data)
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
		return false
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
