package desktop

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:mcp"
import "cons32:simulator/debugui"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

REFRESH_HZ :: 60
MAX_FRAME_LAG_MS :: 100

main :: proc() {
	options, ok := parse_options(os.args[1:])
	if !ok {
		fmt.eprintln(USAGE)
		os.exit(2)
	}
	if !open_desktop(options) {
		os.exit(1)
	}
}

// Runs the program in a window and checkpoints any remaining disk changes on close.
open_desktop :: proc(options: Options) -> bool {
	system: machine.Machine
	if !machine.init(&system, ram_bytes = options.ram_bytes) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		return false
	}
	defer machine.destroy(&system)
	if !load_options(&system, options) {
		return false
	}
	if options.hotspots != "" && !machine.hotspot_start(&system) {
		fmt.eprintln("Could not start the hotspot sampler")
		return false
	}
	ran := open_window(&system, options)
	reported := options.hotspots == "" || machine.write_hotspots(&system, options.hotspots)
	return machine.close_disk_session(&system) && ran && reported
}

open_window :: proc(system: ^machine.Machine, options: Options) -> bool {
	if sdl.Init({.VIDEO, .GAMECONTROLLER}) != 0 {
		return sdl_error("Could not initialize the desktop")
	}
	defer sdl.Quit()
	width, height := machine.frame_size(system)
	window := sdl.CreateWindow("CONS-32", sdl.WINDOWPOS_CENTERED, sdl.WINDOWPOS_CENTERED,
		i32(width), i32(height), sdl.WINDOW_RESIZABLE)
	if window == nil {
		return sdl_error("Could not open the display")
	}
	defer sdl.DestroyWindow(window)
	sdl.StartTextInput()
	renderer := sdl.CreateRenderer(window, -1, {})
	if renderer == nil {
		return sdl_error("Could not create a renderer")
	}
	defer sdl.DestroyRenderer(renderer)
	audio := start_audio()
	if options.once && audio.id == 0 {
		return false
	}
	defer if audio.id != 0 {
		sdl.CloseAudioDevice(audio.id)
	}
	return run_desktop(system, renderer, &audio, options)
}

load_image :: proc(system: ^machine.Machine, path: string) -> bool {
	file, open_error := os.open(path)
	if open_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(open_error))
		return false
	}
	defer os.close(file)
	data, alloc_error := make([]byte, machine.NATIVE_IMAGE_CAPACITY + 1)
	if alloc_error != nil {
		fmt.eprintln("Could not allocate the native image buffer")
		return false
	}
	defer delete(data)
	count, read_error := os.read_full(file, data)
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return false
	}
	if !machine.load_native(system, data[:count]) {
		fmt.eprintfln("%s: %s", path, machine.native_load_error(system, data[:count]))
		return false
	}
	return true
}

sdl_error :: proc(message: string) -> bool {
	fmt.eprintfln("%s: %s", message, sdl.GetError())
	return false
}

run_desktop :: proc(
	system: ^machine.Machine,
	renderer: ^sdl.Renderer,
	audio: ^Audio_Output,
	options: Options,
) -> bool {
	pixels, alloc_error := make([]byte, machine.MAX_RGB_BYTES)
	if alloc_error != nil {
		fmt.eprintln("Could not allocate a framebuffer")
		return false
	}
	defer delete(pixels)
	display: Display
	defer if display.texture != nil {
		sdl.DestroyTexture(display.texture)
	}
	controllers: Controllers
	defer close_controllers(&controllers)
	debugger: Debugger
	debugger_init(&debugger, !options.once)
	defer debugger_destroy(&debugger)
	if !debugger_start(&debugger, system, options) {
		return false
	}
	listener: mcp.Attach_Listener
	if debugger.attach && !mcp.attach_listen(&listener, options.listen) {
		return false
	}
	defer if debugger.attach {
		mcp.attach_close(&listener)
	}

	frame_ms: u32
	terminal := false
	was_paused := false
	remaining := options.vblanks
	frame_deadline := sdl.GetTicks()
	for poll_input(system, &controllers, &debugger) {
		if debugger.toggle {
			debugger_toggle(&debugger, system)
		}
		if debugger.attach {
			mcp.attach_service(&listener, &debugger.view)
		}
		paused := debugger_paused(&debugger) && !terminal
		if paused && !was_paused && options.hotspots != "" && !machine.write_hotspots(system, options.hotspots) {
			return false
		}
		was_paused = paused
		if !terminal && !paused {
			state, ok := advance_frame(system, &debugger, &remaining)
			if !ok {
				return false
			}
			terminal = state.phase == .Halted
		}

		machine.disk_session_poll(system)
		if !present(system, renderer, &display, pixels, paused) {
			return false
		}
		if debugger.open {
			debugger_frame(&debugger)
		}
		if audio.id != 0 && paused {
			silence_audio(audio)
		} else if audio.id != 0 && !play_samples(system, audio, terminal) {
			return sdl_error("Could not queue audio")
		}
		if options.once && (terminal || (options.vblanks != 0 && remaining == 0)) {
			fmt.printfln("Presented %d x %d framebuffer at clock %d",
				display.width, display.height, machine.inspect(system).clocks)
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
	if options.frame != "" {
		return export_frame(options.frame, display, pixels)
	}
	return true
}

// Waits for the next frame's deadline. A late wake-up borrows time from the next frame instead of
// slowing the audio clock.
wait_for_frame :: proc(frame_ms, frame_deadline: ^u32) {
	frame_ms^ += 1000
	frame_deadline^ += frame_ms^ / REFRESH_HZ
	frame_ms^ %= REFRESH_HZ
	now := sdl.GetTicks()
	delay := i32(frame_deadline^ - now)
	if delay > 0 {
		sdl.Delay(u32(delay))
	} else if delay < -MAX_FRAME_LAG_MS {
		frame_deadline^ = now
	}
}

// An active debugger runs the frame through the view. A breakpoint, pending target or fault can
// stop the run and leave the desktop open for inspection.
// Counted vblanks exist only under --once, where the debugger opens only for the test hook, which
// sets no breakpoints, so they run as before.
advance_frame :: proc(
	system: ^machine.Machine,
	debugger: ^Debugger,
	remaining: ^u32,
) -> (
	machine.State,
	bool,
) {
	state: machine.State
	ok := true
	if remaining^ != 0 || !debugger_active(debugger) {
		// Present and drain audio at the actual guest vblank, including in unpaced runs.
		result: machine.Run_Result
		result, ok = machine.run_vblanks(system, 1)
		state = result.state
		if remaining^ != 0 {
			remaining^ -= 1
		}
	} else {
		stop := debugview.advance(&debugger.view, machine.clocks_to_vblank(system))
		if debugger.open && stop != .Budget && stop != .Paused {
			debugui.report_stop(debugger.ui, &debugger.view, stop)
		}
		state = machine.inspect(system)
	}
	if state.fault != .None && !debugger_active(debugger) {
		fmt.eprintfln("CPU fault: %v at clock %d", state.fault, state.clocks)
		return state, false
	}
	if !ok {
		fmt.eprintfln("Vblank budget exhausted after %d clocks", state.clocks)
	}
	return state, ok
}
