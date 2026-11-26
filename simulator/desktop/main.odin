package desktop

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:native"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

CLOCK_HZ :: 16_000_000
REFRESH_HZ :: 60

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
	if !machine.init(&system) {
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
	if options.once && audio == 0 {
		return false
	}
	defer if audio != 0 {
		sdl.CloseAudioDevice(audio)
	}
	return run_desktop(system, renderer, audio, options)
}

load_image :: proc(system: ^machine.Machine, path: string) -> bool {
	file, open_error := os.open(path)
	if open_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(open_error))
		return false
	}
	defer os.close(file)
	data, alloc_error := make([]byte, native.MAX_IMAGE_BYTES + 1)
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
		fmt.eprintfln("%s: invalid CONS-32 native image", path)
		return false
	}
	return true
}

sdl_error :: proc(message: string) -> bool {
	fmt.eprintfln("%s: %s", message, sdl.GetError())
	return false
}

start_audio :: proc() -> sdl.AudioDeviceID {
	if sdl.InitSubSystem({.AUDIO}) != 0 {
		sdl_error("Audio output unavailable")
		return 0
	}
	spec := sdl.AudioSpec{
		freq = machine.SAMPLE_RATE,
		format = sdl.AUDIO_S16SYS,
		channels = machine.SAMPLE_CHANNELS,
		samples = 512,
	}
	audio := sdl.OpenAudioDevice(nil, false, &spec, nil, {})
	if audio == 0 {
		sdl_error("Audio output unavailable")
		return 0
	}
	sdl.PauseAudioDevice(audio, false)
	return audio
}

run_desktop :: proc(
	system: ^machine.Machine,
	renderer: ^sdl.Renderer,
	audio: sdl.AudioDeviceID,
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

	frame_clock: u32
	frame_ms: u32
	terminal := false
	remaining := options.vblanks
	for poll_input(system, &controllers) {
		frame_start := sdl.GetTicks()
		if !terminal {
			state, ok := advance_frame(system, &frame_clock, &remaining)
			if !ok {
				return false
			}
			terminal = state.phase == .Halted
		}

		if !present(system, renderer, &display, pixels) {
			return false
		}
		if audio != 0 && !play_samples(system, audio) {
			return sdl_error("Could not queue audio")
		}
		if options.once && (terminal || (options.vblanks != 0 && remaining == 0)) {
			fmt.printfln("Presented %d x %d framebuffer at clock %d",
				display.width, display.height, machine.inspect(system).clocks)
			break
		}
		frame_ms += 1000
		period := frame_ms / REFRESH_HZ
		frame_ms %= REFRESH_HZ
		elapsed := sdl.GetTicks() - frame_start
		if !options.once && elapsed < period {
			sdl.Delay(period - elapsed)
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

advance_frame :: proc(system: ^machine.Machine, frame_clock, remaining: ^u32) -> (machine.State, bool) {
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
		state = run_frame_clocks(system, frame_clock^ / REFRESH_HZ)
		frame_clock^ %= REFRESH_HZ
	}
	if state.fault != .None {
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

play_samples :: proc(system: ^machine.Machine, audio: sdl.AudioDeviceID) -> bool {
	bytes_per_frame :: size_of(i16) * machine.SAMPLE_CHANNELS
	frames: [machine.SAMPLE_CHANNELS * machine.SAMPLE_CAPACITY]i16
	count := machine.read_audio(system, frames[:])
	if count == 0 {
		return true
	}
	if sdl.GetQueuedAudioSize(audio) > bytes_per_frame * machine.SAMPLE_CAPACITY {
		sdl.ClearQueuedAudio(audio)
	}
	return sdl.QueueAudio(audio, &frames[0], u32(bytes_per_frame * count)) == 0
}
