/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "cons32:simulator/debugview"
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

// The TIME lines (plan ruling F20): the split of C, the modelled cursor with its event, and the
// costliest commands. Edges are the cost model's, not physical time.
@(private)
gfx2_timeline_lines :: proc(b: debugview.Gfx_Timeline_Brief) -> (lines: [5]string, count: int) {
	band :: proc(word: u32) -> string {
		return "-" if word == 0xFFFF_FFFF else fmt.tprintf("%d", word)
	}
	s := b.summary
	lines[0] = fmt.tprintf("TIME  C %d  base 64  commands %d  memory 4096+%d  events %d",
		s.cost, s.command_edges, s.memory_edges - 4096, s.events)
	count = 1
	if event, has := b.now.?; has {
		cursor, _ := s.cursor.?
		name := machine.EVENT_KINDS[event.kind % len(machine.EVENT_KINDS)]
		place := "@-"
		if event.kind == 1 || event.kind == 2 {
			name = machine.gfx_opcode_name(event.header >> 24)
			place = fmt.tprintf("@%d", event.index)
		}
		lines[count] = fmt.tprintf("TIME  now %d/%d (modelled)  #%d %s %s band %s +%d",
			cursor, s.cost, b.now_ordinal, name, place, band(event.band), cursor - event.start)
		count += 1
	}
	for i in 0 ..< b.top_count {
		event := b.top[i]
		percent := u64(event.duration) * 100 / u64(max(s.cost, 1))
		lines[count] = fmt.tprintf("TIME  top #%d %s @%d band %s  %d edges  %d%%",
			b.top_ordinal[i], machine.gfx_opcode_name(event.header >> 24), event.index, band(event.band),
			event.duration, percent)
		count += 1
	}
	return
}

// The bus contract and refresh signals; present on both devices (contract 8 is V1).
@(private)
bus_line :: proc(bus: machine.Bus_State) -> string {
	return fmt.tprintf("BUS   contract %d  refresh age %d  edges %d  stalls %d",
		bus.contract, bus.refresh_age, bus.refresh_edges, bus.refresh_stall_edges)
}
