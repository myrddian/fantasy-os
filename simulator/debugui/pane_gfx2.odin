/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "cons32:simulator/machine"

// The Graphics V2 lines of the I/O pane (Stage 6, Task 5). They come from the state the machine
// package read through cons32_gfx_frame and cons32_video_peek, so no V1 offset is touched.

@(private)
gfx2_lines :: proc(g: machine.Gfx2_State) -> [4]string {
	frames := [3]string{"idle", "running", "complete"}
	commits := [4]string{"none", "validating", "pending", "refused"}
	uploads := [3]string{"idle", "open", "draining"}
	stop := "STOP" if g.control & 1 != 0 else "-"
	once := "ONCE" if g.control & 2 != 0 else "-"
	deferred := "yes" if g.deferred else "no"
	return {
		fmt.tprintf("GFX2  frame %s  commit %s  %s %s  started %d  published %d",
			frames[g.frame_state % 3], commits[g.commit_state & 3], stop, once, g.frame_started, g.frame_published),
		fmt.tprintf("GFX2  cost %d  left %d  window %d  deferred %s  refused %d",
			g.frame_cost, g.frame_remaining, g.copy_window, deferred, g.commit_refusals),
		fmt.tprintf("PAGES raster %08X front %d  scene %08X front %d  %dx%d",
			g.raster_page, g.raster_front, g.scene_page, g.scene_front, g.scene_width, g.scene_height),
		fmt.tprintf("UPLOAD %s  level %d  left %d  refused %d",
			uploads[g.upload_state % 3], g.upload_level, g.upload_remaining, g.upload_refusals),
	}
}

// The bus contract and refresh signals; present on both devices (contract 8 is V1).
@(private)
bus_line :: proc(bus: machine.Bus_State) -> string {
	return fmt.tprintf("BUS   contract %d  refresh age %d  edges %d  stalls %d",
		bus.contract, bus.refresh_age, bus.refresh_edges, bus.refresh_stall_edges)
}
