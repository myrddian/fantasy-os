/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:testing"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// frame_read bounds follow the raster size, which V2 keeps in RASTER (video word 0) as V1 does.
@(test)
frame_rectangle_follows_the_v2_raster :: proc(t: ^testing.T) {
	context.allocator = context.temp_allocator
	system: machine.Machine
	if !testing.expect(t, machine.init(&system, config = machine.V2_MIN_CONFIG)) {
		return
	}
	defer machine.destroy(&system)
	reply := cpu.cons32_devices_bus(&system.devices[0], .Write, cpu.VIDEO_BASE + machine.RASTER_OFFSET, 1, 15)
	testing.expect_value(t, reply, cpu.BUS_READY)
	for _ in 0 ..< cpu.cons32_machine_vblank_clocks(&system.devices[0], 1) {
		cpu.cons32_devices_tick(&system.devices[0])
	}
	width, height := machine.frame_size(&system)
	testing.expect_value(t, width, 1024)
	testing.expect_value(t, height, 768)

	inside, _ := json.parse_string(`{"x":1016,"y":760,"w":8,"h":8,"layer":"raster"}`)
	rectangle, message := frame_rectangle(&system, inside.(json.Object))
	testing.expect_value(t, message, "")
	testing.expect(t, rectangle.raster)
	outside, _ := json.parse_string(`{"x":1017,"y":760,"w":8,"h":8,"layer":"raster"}`)
	_, message = frame_rectangle(&system, outside.(json.Object))
	testing.expect_value(t, message, "The rectangle must lie inside the 1024x768 frame")
}
