package desktop

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:mcp"
import "cons32:simulator/debugui"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

CLOCK_HZ :: 16_000_000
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

// Runs the program in a window and then writes the medium when --disk-out asks for it.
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
	ran := open_window(&system, options)
	if options.disk_out != "" && !machine.save_disk_file(&system, options.disk_out) {
		return false
	}
	return ran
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

	frame_clock: u32
	frame_ms: u32
	terminal := false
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
		if !terminal && !paused {
			state, ok := advance_frame(system, &debugger, &frame_clock, &remaining)
			if !ok {
				return false
			}
			terminal = state.phase == .Halted
		}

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
	frame_clock, remaining: ^u32,
) -> (
	machine.State,
	bool,
) {
	state: machine.State
	ok := true
	if remaining^ != 0 {
		// Present and drain audio once per vblank, even when running without a host delay.
		result: machine.Run_Result
		result, ok = machine.run_vblanks(system, 1)
		state = result.state
		remaining^ -= 1
	} else {
		frame_clock^ += CLOCK_HZ
		budget := frame_clock^ / REFRESH_HZ
		frame_clock^ %= REFRESH_HZ
		if debugger_active(debugger) {
			// Why a running machine stopped goes to the command row, as a command's result does.
			stop := debugview.advance(&debugger.view, budget)
			if debugger.open && stop != .Budget && stop != .Paused {
				debugui.report_stop(debugger.ui, &debugger.view, stop)
			}
			state = machine.inspect(system)
		} else {
			state = run_frame_clocks(system, budget)
		}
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

run_frame_clocks :: proc(system: ^machine.Machine, budget: u32) -> machine.State {
	remaining := budget
	state: machine.State
	for remaining != 0 {
		step := min(remaining, machine.MAX_CLOCKS)
		result, _ := machine.run_clocks(system, step)
		state = result.state
		if state.fault != .None || state.phase == .Halted {
			break
		}
		remaining -= step
	}
	return state
}
