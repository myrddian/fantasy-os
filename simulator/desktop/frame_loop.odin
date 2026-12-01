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
		if debugger.attach {
			mcp.attach_service(listener, &debugger.view)
		}
		paused := debugger_paused(debugger) && !terminal
		if paused && !was_paused {
			meter.frames = 0
			if options.hotspots != "" && !machine.write_hotspots(system, options.hotspots) {
				return false
			}
		}
		was_paused = paused
		edges: u64
		if !terminal && !paused {
			before := machine.clock_count(system)
			state, ok := advance_frame(system, debugger, &remaining)
			if !ok {
				return false
			}
			terminal = state.phase == .Halted
			edges = state.clocks - before
		}

		if !present_frame(system, output, debugger, paused, terminal, meter.last_mhz) {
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
	system: ^machine.Machine, output: ^Frame_Output, debugger: ^Debugger,
	paused, terminal: bool, host_mhz: f64,
) -> bool {
	machine.disk_session_poll(system)
	if !present(system, output.renderer, output.display, output.pixels, paused) {
		return false
	}
	if debugger.open {
		debugger.ui.host_max_cpu_mhz = host_mhz
		debugger_frame(debugger)
	}
	if output.audio.id != 0 && paused {
		silence_audio(output.audio)
	} else if output.audio.id != 0 && !play_samples(system, output.audio, terminal) {
		return sdl_error("Could not queue audio")
	}
	return true
}
