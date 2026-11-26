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
	options, parsed := parse_options(os.args[1:])
	if !parsed {
		report_usage()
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
	ran := open_window(&system, options.once)
	if options.disk_out != "" && !machine.save_disk_file(&system, options.disk_out) {
		return false
	}
	return ran
}

open_window :: proc(system: ^machine.Machine, once: bool) -> bool {
	if sdl.Init({.VIDEO, .GAMECONTROLLER}) != 0 {
		return sdl_error("Could not initialize the desktop")
	}
	defer sdl.Quit()
	window := sdl.CreateWindow("CONS-32", sdl.WINDOWPOS_CENTERED, sdl.WINDOWPOS_CENTERED,
		machine.SCREEN_WIDTH, machine.SCREEN_HEIGHT, sdl.WINDOW_RESIZABLE)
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
	if sdl.RenderSetLogicalSize(renderer, machine.SCREEN_WIDTH, machine.SCREEN_HEIGHT) != 0 {
		return sdl_error("Could not set the display size")
	}
	texture := sdl.CreateTexture(renderer, .RGB24, .STREAMING, machine.SCREEN_WIDTH, machine.SCREEN_HEIGHT)
	if texture == nil {
		return sdl_error("Could not create a framebuffer texture")
	}
	defer sdl.DestroyTexture(texture)

	audio := start_audio()
	if once && audio == 0 {
		return false
	}
	defer if audio != 0 {
		sdl.CloseAudioDevice(audio)
	}
	return run_desktop(system, renderer, texture, audio, once)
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
	texture: ^sdl.Texture,
	audio: sdl.AudioDeviceID,
	once: bool,
) -> bool {
	pixels, alloc_error := make([]byte, machine.RGB_BYTES)
	if alloc_error != nil {
		fmt.eprintln("Could not allocate a framebuffer")
		return false
	}
	defer delete(pixels)
	controllers: Controllers
	defer close_controllers(&controllers)

	frame_clock: u32
	frame_ms: u32
	terminal := false
	for poll_input(system, &controllers) {
		frame_start := sdl.GetTicks()
		frame_clock += CLOCK_HZ
		budget := frame_clock / REFRESH_HZ
		frame_clock %= REFRESH_HZ
		for !terminal && budget != 0 {
			step := min(budget, machine.MAX_CLOCKS)
			result, _ := machine.run_clocks(system, step)
			budget -= step
			if result.state.fault != .None {
				fmt.eprintfln("CPU fault: %v at clock %d", result.state.fault, result.state.clocks)
				return false
			}
			terminal = result.state.phase == .Halted
		}

		machine.frame_rgb(system, pixels)
		if sdl.UpdateTexture(texture, nil, &pixels[0], 3 * machine.SCREEN_WIDTH) != 0 ||
		   sdl.RenderClear(renderer) != 0 || sdl.RenderCopy(renderer, texture, nil, nil) != 0 {
			return sdl_error("Could not present the framebuffer")
		}
		sdl.RenderPresent(renderer)

		if audio != 0 && !play_samples(system, audio) {
			return sdl_error("Could not queue audio")
		}
		if once && terminal {
			fmt.printfln("Presented %d x %d framebuffer at clock %d",
				machine.SCREEN_WIDTH, machine.SCREEN_HEIGHT, machine.inspect(system).clocks)
			return true
		}
		frame_ms += 1000
		period := frame_ms / REFRESH_HZ
		frame_ms %= REFRESH_HZ
		elapsed := sdl.GetTicks() - frame_start
		if !once && elapsed < period {
			sdl.Delay(period - elapsed)
		}
	}
	return true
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
