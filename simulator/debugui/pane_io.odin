/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "core:strings"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

IO_ROWS :: 17

pane_io :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect) {
	visible := pane_rows(body)
	cols := pane_cols(body)
	if visible == 0 || cols == 0 {
		return
	}
	lines: [IO_ROWS + machine.SEQUENCER_CHANNELS]string
	io := io_lines(debugview.io_state(v))
	copy(lines[:IO_ROWS], io[:])
	count := IO_ROWS
	if channels, available := debugview.sequencer_state(v); available {
		for channel in channels {
			lines[count] = sequencer_line(channel)
			count += 1
		}
	}
	wrapped := wrap_io_lines(lines[:count], cols)
	last_top := max(len(wrapped) - visible, 0)
	ui.io_top = clamp(ui.io_top + wheel_rows(ui, body), 0, last_top)
	if _, _, over := pointer_cell(ui, body); over && last_top > 0 {
		set_hover(ui, .IO_Scroll, 0)
	}

	for row in 0 ..< min(visible, len(wrapped)) {
		pane_row(ui, body, row, wrapped[ui.io_top + row])
	}
}

@(private = "file")
wrap_io_lines :: proc(lines: []string, cols: int) -> []string {
	wrapped := make([dynamic]string, 0, len(lines), context.temp_allocator)
	for original in lines {
		line := original
		if len(line) > cols {
			line = strings.trim_left(line, " ")
		}
		for len(line) > cols {
			end := strings.last_index_byte(line[:cols + 1], ' ')
			if end <= 0 {
				end = cols
			}
			append(&wrapped, line[:end])
			line = strings.trim_left(line[end:], " ")
		}
		append(&wrapped, line)
	}
	return wrapped[:]
}

@(private = "file")
io_lines :: proc(s: machine.IO_State) -> [IO_ROWS]string {
	input_next := word_or_empty(s.input_next, s.input_count != 0)
	mail_in := word_or_empty(s.mail_in, s.mail_flags & 1 != 0)
	mail_out := word_or_empty(s.mail_out, s.mail_flags & 2 != 0)
	text_modes := [3]string{"raster", "text", "overlay"}
	render_states := [3]string{"idle", "busy", "ready"}
	video := s.video
	return {
		fmt.tprintf("IRQ   line %d  pending %02X  enable %02X", int(s.irq_line), s.irq_pending, s.irq_enable),
		"      bits 0-8: timer0 timer1 input disk mail sound vblank signal sequencer",
		timer_line(0, s.timers[0]),
		timer_line(1, s.timers[1]),
		fmt.tprintf("INPUT %d/%d  dropped %d  next %s", s.input_count, machine.INPUT_CAPACITY, s.input_dropped, input_next),
		disk_line(s),
		fmt.tprintf("MAIL  host->guest %s  guest->host %s", mail_in, mail_out),
		fmt.tprintf("VIDEO %dx%d  MODE %s  cursor %d,%d  style %04X",
			video.width, video.height, text_modes[s.text_mode], s.cursor_x, s.cursor_y, s.cursor_style),
		fmt.tprintf("      render %s  frame %d  published %d",
			render_states[video.status & 3], video.frame, video.published),
		fmt.tprintf("      sprites drawn %d  dropped %d", video.sprite_result & 0xFF, video.sprite_result >> 16 & 0xFF),
		fmt.tprintf("SOUND master L %d R %d  PCM ended %02X", s.sound.volume_left, s.sound.volume_right, s.sound.ended),
		fmt.tprintf("      PCM play %02X  synth gate %02X", s.sound.playing, s.sound.gated),
		copper_line("scene", video.scene_copper),
		copper_line("display", video.display_copper),
		raster_page_line("640x480", video.raster_640),
		raster_page_line("1024x768", video.raster_1024),
		blitter_line(video.blitter),
	}
}

@(private = "file")
copper_line :: proc(domain: string, copper: machine.Copper_State) -> string {
	working := "on" if copper.working.enabled else "off"
	effective := fmt.tprintf("bank %d", copper.effective.bank) if copper.effective.enabled else "off"
	if copper.bad_list {
		effective = fmt.tprintf("bad entry %d", copper.bad_entry)
	}
	return fmt.tprintf("COPPER %s  working %s bank %d  effective %s", domain, working, copper.working.bank, effective)
}

@(private = "file")
raster_page_line :: proc(size: string, raster: machine.Raster_Page_State) -> string {
	requested := "buffered" if raster.requested else "direct"
	active := "buffered" if raster.active else "direct"
	return fmt.tprintf("RASTER %s  req %s  active %s  front %d  pending %d  flips %d",
		size, requested, active, raster.front_page, int(raster.flip_pending), raster.flips)
}

@(private = "file")
blitter_line :: proc(blitter: machine.Blitter_State) -> string {
	state := "busy" if blitter.busy else "idle"
	return fmt.tprintf("BLITTER %s  result %d  %d/%d edges left", state, blitter.result, blitter.remaining, blitter.edges)
}

@(private = "file")
timer_line :: proc(n: int, timer: machine.IO_Timer) -> string {
	if timer.period == 0 {
		return fmt.tprintf("TIMER %d  off", n)
	}
	return fmt.tprintf("TIMER %d  %d/%d clocks left  expired %d", n, timer.remaining, timer.period, int(timer.expired))
}

@(private = "file")
disk_line :: proc(s: machine.IO_State) -> string {
	if s.disk_status == 1 {
		op := "read" if s.disk_command == 1 else "write"
		return fmt.tprintf("DISK  busy %s  LBA %d", op, s.disk_lba)
	}
	states := [5]string{"idle", "busy", "complete", "invalid LBA", "media error"}
	return fmt.tprintf("DISK  %s  LBA %d", states[s.disk_status], s.disk_lba)
}

@(private = "file")
word_or_empty :: proc(word: u32, present: bool) -> string {
	return fmt.tprintf("%08X", word) if present else "-"
}

@(private = "file")
sequencer_line :: proc(s: machine.Sequencer_Channel) -> string {
	wait := machine.Sequencer_Wait(s.wait)
	target := ""
	switch wait {
	case .Programmed:
		target = fmt.tprintf(" mode %d target %08X", s.wait_mode, s.target_low)
	case .Timed:
		target = fmt.tprintf(" edge %d", u64(s.target_high) << 32 | u64(s.target_low))
	case .Publication:
		target = fmt.tprintf(" frame %d", s.target_low)
	case .Disk:
		target = fmt.tprintf(" LBA %d", s.target_low)
	case .Latch:
		target = fmt.tprintf(" at %08X", s.request_address)
	case .None, .Bus, .Producer_Data, .PCM, .Blitter:
	}
	return fmt.tprintf("SEQ %d  %v  PC %d  %s %s  wait %s%s",
		s.channel, machine.Sequencer_State(s.state), s.pc, word_or_empty(s.word0, s.pair_valid & 1 != 0),
		word_or_empty(s.word1, s.pair_valid & 2 != 0), machine.sequencer_wait_name(wait), target)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
