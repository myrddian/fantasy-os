package videobench

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strconv"
import "core:time"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

SCENE_WIDTH :: 640
SCENE_HEIGHT :: 480
FRAME_EDGES :: 266_667
SPRITE_SAMPLES :: 393_216
RENDER_EDGES :: 175_616
TILE_RAM :: 0xf0200000
SPRITE_TABLE :: 0xf0250000

main :: proc() {
	iterations, ok := parse_iterations(os.args[1:])
	if !ok {
		fmt.eprintln("Usage: cons32-videobench [--iterations N]")
		os.exit(2)
	}
	if !benchmark(iterations) {
		os.exit(1)
	}
}

parse_iterations :: proc(args: []string) -> (int, bool) {
	if len(args) == 0 {
		return 60, true
	}
	if len(args) != 2 || args[0] != "--iterations" {
		return 0, false
	}
	for digit in args[1] {
		if digit < '0' || digit > '9' {
			return 0, false
		}
	}
	value, ok := strconv.parse_int(args[1], 10)
	return value, ok && value > 0 && value <= max(int) / (2 * size_of(time.Duration))
}

benchmark :: proc(iterations: int) -> bool {
	system: machine.Machine
	if !machine.init(&system) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		return false
	}
	defer machine.destroy(&system)

	pixels, pixel_error := make([]byte, machine.MAX_RGB_BYTES)
	if pixel_error != nil {
		fmt.eprintln("Could not allocate the framebuffer")
		return false
	}
	defer delete(pixels)

	timings, timing_error := make([]time.Duration, 2 * iterations)
	if timing_error != nil {
		fmt.eprintln("Could not allocate timing samples")
		return false
	}
	defer delete(timings)
	render := timings[:iterations]
	compose := timings[iterations:]

	devices := &system.devices[0]
	if !setup_scene(devices) {
		return false
	}
	for i in 0..<iterations {
		start := time.tick_now()
		reply := cpu.cons32_devices_bus(devices, .Write, cpu.VIDEO_BASE + 0x004, 1, 15)
		render[i] = time.tick_since(start)
		edges, _ := machine.video_peek(&system, machine.VIDEO_RENDER_EDGES_OFFSET)
		samples, _ := machine.video_peek(&system, machine.VIDEO_SPRITE_SAMPLES_OFFSET)
		if reply != cpu.BUS_READY || edges != RENDER_EDGES || samples != SPRITE_SAMPLES {
			fmt.eprintfln("Unexpected benchmark workload: render_edges=%d sprite_samples=%d", edges, samples)
			return false
		}
		// At 16 MHz and 60 Hz, every third vblank takes one edge fewer.
		interval := FRAME_EDGES - int(i % 3 == 2)
		for _ in 0..<interval {
			cpu.cons32_devices_tick(devices)
		}

		start = time.tick_now()
		composed := machine.frame_rgb(&system, pixels)
		compose[i] = time.tick_since(start)
		if !composed {
			fmt.eprintln("Could not compose the framebuffer")
			return false
		}
	}
	fmt.printfln("render_edges=%d render_ns=%d compose_ns=%d", RENDER_EDGES, i64(median(render)), i64(median(compose)))
	return true
}

median :: proc(samples: []time.Duration) -> time.Duration {
	slice.sort(samples)
	upper := samples[len(samples) / 2]
	lower := samples[(len(samples) - 1) / 2]
	return lower + (upper - lower) / 2
}

setup_scene :: proc(devices: ^u8) -> bool {
	registers := [?][2]u32{
		{0x010, 1},
		{0x014, SCENE_HEIGHT << 16 | SCENE_WIDTH},
		{0x040, 0x007}, // BG0 at priority 3.
		{0x060, 0x3005}, // BG1 affine and wrapping at priority 2.
		{0x068, 56756}, // cos(30 degrees) in 16.16.
		{0x06c, 0xffff8000}, // -sin(30 degrees).
		{0x070, 32768},
		{0x074, 56756},
		{0x080, 3}, // The 1280 x 960 scene window is clipped to the 1024 x 768 raster.
		{0x08c, cpu.HIRES_HEIGHT << 16 | cpu.HIRES_WIDTH},
	}
	for reg in registers {
		if !write_video(devices, cpu.VIDEO_BASE + reg[0], reg[1]) {
			return false
		}
	}

	// Populate every tile of the large sprite with opaque texels.
	for offset in 0..<4096 * 32 / 4 {
		if !write_video(devices, TILE_RAM + u32(4 * offset), 0x76543211) {
			return false
		}
	}

	// 640 x 480 destination samples with a 512 x 512 affine source.
	// The inverse scales are 512/640 and 512/480 in 16.16.
	large := [?]u32{
		0, 0, 63 << 24 | 63 << 16, 0x113,
		52429, 0, 0, 69905, 0, (SCENE_HEIGHT - 1) << 16 | (SCENE_WIDTH - 1),
	}
	// The remaining 336 x 256 samples exactly fill the budget.
	small := [?]u32{0, 0, 31 << 24 | 41 << 16, 0x201}
	return write_sprite(devices, 0, large[:]) && write_sprite(devices, 1, small[:])
}

write_sprite :: proc(devices: ^u8, index: u32, words: []u32) -> bool {
	for word, offset in words {
		if !write_video(devices, SPRITE_TABLE + 64 * index + u32(4 * offset), word) {
			return false
		}
	}
	return true
}

write_video :: proc(devices: ^u8, address, value: u32) -> bool {
	reply: u64
	if address < TILE_RAM {
		reply = cpu.cons32_devices_bus(devices, .Write, address, value, 15)
	} else {
		reply = cpu.cons32_video_bus(devices, .Write, address, value, 15, 1)
	}
	if reply != cpu.BUS_READY {
		fmt.eprintfln("Could not write graphics address %08x", address)
		return false
	}
	return true
}
