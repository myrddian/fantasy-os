/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package gfxdiff

import "core:fmt"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// One composed frame: the RGB bytes and the dimensions that cons32_video_compose reported. The
// pixel buffer is allocated once per side and reused at every checkpoint.
Frame :: struct {
	pixels: []byte,
	width:  u32,
	height: u32,
}

frame_make :: proc() -> Frame {
	return {pixels = make([]byte, machine.MAX_RGB_BYTES)}
}

frame_delete :: proc(frame: ^Frame) {
	delete(frame.pixels)
	frame^ = {}
}

// Composes the published picture of system. The dimensions come from the compositor itself, the
// one composition path of both devices (ABI v22 ruling A4), not from a register.
compose :: proc(system: ^machine.Machine, frame: ^Frame) -> bool {
	capacity := u32(len(frame.pixels))
	devices, pixels := &system.devices[0], &frame.pixels[0]
	return cpu.cons32_video_compose(devices, pixels, capacity, &frame.width, &frame.height) != 0
}

// Composes both machines at checkpoint n and compares dimensions, then bytes. Prints the first
// difference and returns false when they differ. A frame of one colour is refused unless the guest
// said that this checkpoint may have one.
compare_checkpoint :: proc(
	n: string, first, second: ^machine.Machine, a, b: ^Frame, uniform_allowed: bool,
) -> bool {
	if !compose(first, a) || !compose(second, b) {
		fmt.printfln("checkpoint %s: a frame could not be composed", n)
		return false
	}
	if a.width != b.width || a.height != b.height {
		fmt.printfln("checkpoint %s: v1 %d x %d v2 %d x %d", n, a.width, a.height, b.width, b.height)
		return false
	}
	// A checkpoint follows drawing, so a frame of one colour is a picture that never reached the
	// display, and two such frames would compare equal and prove nothing. A guest that means to
	// show one says so in the word it posts.
	for frame, side in ([]^Frame{a, b}) {
		if !uniform_allowed && uniform(frame) {
			label := "v1" if side == 0 else "v2"
			fmt.printfln("checkpoint %s: %s frame is uniform, %06x", n, label, rgb_at(frame, 0))
			return false
		}
	}
	count := int(3 * a.width * a.height)
	for offset := 0; offset < count; offset += 3 {
		left, right := rgb_at(a, offset), rgb_at(b, offset)
		if left != right {
			pixel := u32(offset / 3)
			x, y := pixel % a.width, pixel / a.width
			fmt.printfln("checkpoint %s: (%d, %d) v1 %06x v2 %06x", n, x, y, left, right)
			return false
		}
	}
	return true
}

// Whether every pixel of the frame has the colour of the first.
@(private = "file")
uniform :: proc(frame: ^Frame) -> bool {
	count := int(3 * frame.width * frame.height)
	first := rgb_at(frame, 0)
	for offset := 3; offset < count; offset += 3 {
		if rgb_at(frame, offset) != first {
			return false
		}
	}
	return true
}

@(private = "file")
rgb_at :: proc(frame: ^Frame, offset: int) -> u32 {
	p := frame.pixels[offset:offset + 3]
	return u32(p[0]) << 16 | u32(p[1]) << 8 | u32(p[2])
}

// Prints the machine's text screen, the rows that are not blank, so that a guest's own message
// (a refused open, for one) explains a missed checkpoint.
print_console :: proc(system: ^machine.Machine, label: string) {
	for y in 0 ..< cpu.TEXT_ROWS {
		row := machine.text_row(system, y)
		if row != "" {
			fmt.printfln("%s console: %s", label, row)
		}
		delete(row)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
