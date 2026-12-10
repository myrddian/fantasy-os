/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// frame_read (ADR 0028 §5 and Amendment 1 §A6): a rectangle of what the screen shows, the RGB
// that cons32_video_compose makes of the scene, the regions, the raster and the glyph plane, as
// frame export does. layer "raster" reads the displayed raster page's palette indices instead.
// It reads device state only and never advances clocks.

FRAME_TOOL_COUNT :: 1
MAX_FRAME_SIDE :: 64

@(rodata)
FRAME_LAYERS := [?]string{"composed", "raster"}

frame_tools :: proc() -> [FRAME_TOOL_COUNT]Tool {
	rectangle := object_schema("x", "y", "w", "h")
	rectangle.properties["x"] = {type = "integer", minimum = 0, maximum = cpu.HIRES_WIDTH - 1}
	rectangle.properties["y"] = {type = "integer", minimum = 0, maximum = cpu.HIRES_HEIGHT - 1}
	rectangle.properties["w"] = {type = "integer", minimum = 1, maximum = MAX_FRAME_SIDE}
	rectangle.properties["h"] = {type = "integer", minimum = 1, maximum = MAX_FRAME_SIDE}
	rectangle.properties["layer"] = {type = "string", enum_values = FRAME_LAYERS[:]}
	return {
		{"frame_read", "Read up to 64x64 pixels of the shown frame as hex rows: composed RGB, or with " +
			"layer raster the displayed raster page's palette indices.", rectangle},
	}
}

Frame_Rectangle :: struct {
	x, y, w, h: int,
	raster:     bool,
}

frame_rectangle :: proc(
	system: ^machine.Machine,
	arguments: json.Object,
) -> (
	rectangle: Frame_Rectangle,
	message: string,
) {
	x, x_valid := unsigned_argument(arguments["x"], 0, cpu.HIRES_WIDTH - 1)
	y, y_valid := unsigned_argument(arguments["y"], 0, cpu.HIRES_HEIGHT - 1)
	w, w_valid := unsigned_argument(arguments["w"], 1, MAX_FRAME_SIDE)
	h, h_valid := unsigned_argument(arguments["h"], 1, MAX_FRAME_SIDE)
	layer, has_layer := arguments["layer"].(json.String)
	layer_valid := !has_layer || layer == "composed" || layer == "raster"
	if len(arguments) != 4 + int(has_layer) || !x_valid || !y_valid || !w_valid || !h_valid || !layer_valid {
		return {}, "x, y, w and h (1 to 64) are required integers, and layer is composed or raster"
	}
	width, height := machine.frame_size(system)
	if int(x + w) > width || int(y + h) > height {
		return {}, fmt.tprintf("The rectangle must lie inside the %dx%d frame", width, height)
	}
	return {int(x), int(y), int(w), int(h), has_layer && layer == "raster"}, ""
}

// {w, h, layer, rows}: one lowercase hex string per row, 6 digits a pixel for RGB and 2 for an
// index. The reply is written by hand. A 64 x 64 read of RGB, about 25 KiB, fits the 64 KiB cap.
frame_read :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	rectangle, message := frame_rectangle(system, arguments)
	if message != "" {
		return tool_error(call, message)
	}
	pixels: []byte
	width, bytes := 0, 1
	if rectangle.raster {
		pixels = make([]byte, machine.MAX_RGB_BYTES / 3)
		ok: bool
		width, ok = machine.front_raster(system, pixels)
		if !ok {
			delete(pixels)
			return tool_error(call, "The raster layer could not be read")
		}
	} else {
		pixels = make([]byte, machine.MAX_RGB_BYTES)
		if !machine.frame_rgb(system, pixels) {
			delete(pixels)
			return tool_error(call, "The frame could not be composed")
		}
		width, _ = machine.frame_size(system)
		bytes = 3
	}
	defer delete(pixels)
	result: strings.Builder
	defer strings.builder_destroy(&result)
	fmt.sbprintf(&result, `{{"w":%d,"h":%d,"layer":"%s","rows":[`, rectangle.w, rectangle.h,
		"raster" if rectangle.raster else "composed")
	for row in 0 ..< rectangle.h {
		start := bytes * ((rectangle.y + row) * width + rectangle.x)
		strings.write_byte(&result, '"')
		for value in pixels[start:][:bytes * rectangle.w] {
			fmt.sbprintf(&result, "%02x", value)
		}
		strings.write_string(&result, `",` if row + 1 < rectangle.h else `"]}`)
	}
	return structured_reply(call, strings.to_string(result))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
