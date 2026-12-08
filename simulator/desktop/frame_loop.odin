/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:fmt"
import "core:time"
import "cons32:mcp"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

Frame_Output :: struct {
	window:   ^sdl.Window,
	renderer: ^sdl.Renderer,
	audio:    ^Audio_Output,
	display:  ^Display,
	pixels:   []byte,
}

run_frames :: proc(
	system: ^machine.Machine, output: ^Frame_Output, controllers: ^Controllers,
	debugger: ^Debugger, listener: ^mcp.Attach_Listener, options: Options,
) -> bool {
	frame_ms: u32
	terminal := false
	was_paused := false
	remaining := options.vblanks
	frame_deadline := sdl.GetTicks()
	meter: Host_Capacity
	for {
		start := time.tick_now()
		if !poll_input(system, controllers, debugger) {
			break
		}
		if debugger.toggle {
			debugger_toggle(debugger, system)
		}
		before := machine.clock_count(system)
		if !terminal && !options.once {
			terminal = debugger_inspection_point(debugger, system)
		}
		if debugger.attach {
			mcp.attach_service(listener, &debugger.view)
		}
		if debugger.open {
			debugger.ui.host_max_cpu_mhz = meter.last_mhz
			debugger_frame(debugger)
		}
		paused := debugger_paused(debugger) && !terminal
		if paused && !was_paused {
			meter.frames = 0
			if options.hotspots != "" && !machine.write_hotspots(system, options.hotspots) {
				return false
			}
		}
		was_paused = paused
		if !terminal && !paused {
			state, ok := advance_frame(system, debugger, &remaining)
			if !ok {
				return false
			}
			terminal = state.phase == .Halted
		}

		edges := machine.clock_count(system) - before
		if !present_frame(system, output, paused, terminal) {
			return false
		}
		if host_capacity_record(&meter, edges, time.tick_since(start)) && !options.once {
			host_capacity_title(output.window, meter.last_mhz)
		}
		if options.once && (terminal || (options.vblanks != 0 && remaining == 0)) {
			host_capacity_report(meter)
			fmt.printfln("Presented %d x %d framebuffer at clock %d",
				output.display.width, output.display.height, machine.inspect(system).clocks)
			break
		}
		if !options.once {
			wait_for_frame(&frame_ms, &frame_deadline)
		}
	}

	if options.vblanks != 0 && remaining != 0 && !terminal {
		fmt.eprintln("Desktop closed before reaching the requested vblank count")
		return false
	}
	return true
}

present_frame :: proc(
	system: ^machine.Machine, output: ^Frame_Output, paused, terminal: bool,
) -> bool {
	machine.disk_session_poll(system)
	if !present(system, output.renderer, output.display, output.pixels, paused) {
		return false
	}
	if output.audio.id != 0 && paused {
		silence_audio(output.audio)
	} else if output.audio.id != 0 && !play_samples(system, output.audio, terminal) {
		return sdl_error("Could not queue audio")
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
