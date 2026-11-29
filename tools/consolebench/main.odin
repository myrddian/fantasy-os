package consolebench

// The console benchmark (make bench-console). It runs build/kernel-console-bench.c32n, whose
// KernelMain (tests/kernel/console_bench.c, with the lending phases of console_bench_hold.c, the
// console switching phases of console_bench_switch.c and the scene lease phases of
// console_bench_scene.c) runs
// each console operation a fixed number of times and writes the phase's number to a RAM word
// first. The machine runs one clock edge at a time, so each phase's clocks are exact, and so is
// the longest span in it with interrupts off, with the NPC MASKED_SAMPLE clocks into it (0 for a
// shorter one), to find its code in the kernel's symbols. Times are given in clocks and in
// milliseconds at the nominal 16 MHz.

import "core:encoding/endian"
import "core:fmt"
import "core:os"

import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

PHASE_WORD :: 0x1100
PASSED :: 0x600d
PHASES :: 30
CLOCKS_PER_MS :: 16_000
EDGE_LIMIT :: u64(4_000_000_000)
MASKED_SAMPLE :: 3000 // clocks into a masked span at which its NPC is sampled, past kernel_lock

Phase :: struct {
	name:      string,
	count:     u64,
	clocks:    u64,
	masked:    u64, // the longest span with interrupts off
	masked_at: u32, // an NPC inside that span, MASKED_SAMPLE clocks in, to find its code
}

booted: u64 // the clock at which the first phase starts, after boot and a clear

phases := [PHASES]Phase {
	{"setup", 0, 0, 0, 0},
	{"idle (handlers only)", 1, 0, 0, 0},
	{"cons32_putc, no scroll", 2000, 0, 0, 0},
	{"cons32_puts of 40 chars", 40, 0, 0, 0},
	{"scroll (newline at bottom)", 200, 0, 0, 0},
	{"Print line, scrolls", 300, 0, 0, 0},
	{"ConPutAt", 4800, 0, 0, 0},
	{"ConClear", 10, 0, 0, 0},
	{"ConResize, quiet console", 20, 0, 0, 0},
	{"ConResize, printer running", 20, 0, 0, 0},
	{"ConResize 128x64/63, printer", 20, 0, 0, 0},
	{"ConCreatePixels 1024x768+free", 4, 0, 0, 0},
	{"hold key (readies HOLD)", 1, 0, 0, 0},
	{"hold save, 1 page", 1, 0, 0, 0},
	{"GraphicsLend(1), makes HOLD", 1, 0, 0, 0},
	{"GraphicsResume, 1 page", 1, 0, 0, 0},
	{"hold save, 8-thread program", 1, 0, 0, 0},
	{"GraphicsResume, 8 threads", 1, 0, 0, 0},
	{"TaskKill, held 8 threads", 1, 0, 0, 0},
	{"TaskKill, a task not held", 1, 0, 0, 0},
	{"Ctrl+Alt+F1, owner on its console", 1, 0, 0, 0},
	{"Ctrl+Alt+F12 to owner's console", 1, 0, 0, 0},
	{"Ctrl+Alt+F1 over a borrower", 1, 0, 0, 0},
	{"Ctrl+Alt+F12 over it, holds it", 1, 0, 0, 0},
	{"Ctrl+Alt+F2, text to text", 1, 0, 0, 0},
	{"Ctrl+Alt+F1, no graphics owner", 1, 0, 0, 0},
	{"SceneLease + SceneReturn", 50, 0, 0, 0},
	{"TaskKill, a lessee", 1, 0, 0, 0},
	{"TaskKill, frees orphan surface", 1, 0, 0, 0},
	{"a task traps, its end", 1, 0, 0, 0},
}

main :: proc() {
	if len(os.args) != 2 {
		fmt.eprintln("Usage: cons32-consolebench KERNEL-CONSOLE-BENCH.c32n")
		os.exit(2)
	}
	image, err := os.read_entire_file(os.args[1], context.allocator)
	if err != nil {
		fmt.eprintfln("Could not read %s", os.args[1])
		os.exit(2)
	}
	defer delete(image)
	system: machine.Machine
	if !machine.init(&system) || !machine.load_native(&system, image) {
		fmt.eprintln("Could not load the console benchmark")
		os.exit(2)
	}
	defer machine.destroy(&system)
	if !run(&system) {
		os.exit(1)
	}
	report()
}

phase_of :: proc(system: ^machine.Machine) -> int {
	value, _ := endian.get_u32(system.ram[PHASE_WORD:][:4], .Little)
	return int(value) if value < PHASES else 0
}

// Runs the guest to its halt, an edge at a time, charging each edge to the phase it ran in.
run :: proc(system: ^machine.Machine) -> bool {
	state := system.cpu_state
	current := phase_of(system)
	masked_from: u64
	masked_pc: u32
	masked := false
	edges: u64
	for edges < EDGE_LIMIT {
		clocks, retired: u32
		event := cpu.cons32_machine_run(
			state, &system.ram[0], &system.rom[0], system.ram_bytes, &system.devices[0], 1, 0,
			&clocks, &retired,
		)
		edges += u64(clocks)
		now := cpu.cons32_cpu_observe(state, .Clocks)
		ie := cpu.cons32_cpu_observe(state, .IE) != 0
		if !ie && !masked {
			masked, masked_from, masked_pc = true, now, 0
		} else if !ie && masked_pc == 0 && now - masked_from >= MASKED_SAMPLE {
			masked_pc = u32(cpu.cons32_cpu_observe(state, .NPC))
		} else if ie && masked {
			masked = false
			if now - masked_from > phases[current].masked {
				phases[current].masked = now - masked_from
				phases[current].masked_at = masked_pc
			}
		}
		next := phase_of(system)
		phases[current].clocks += u64(clocks)
		if current == 0 && next == 1 && booted == 0 {
			booted = now
		}
		current = next
		if event == .Idle || event == .Trapped {
			tos := cpu.cons32_cpu_observe(state, .TOS)
			if tos != PASSED {
				fmt.eprintfln("The benchmark stopped with %x", tos)
				return false
			}
			return true
		}
	}
	fmt.eprintln("The benchmark did not halt")
	return false
}

report :: proc() {
	fmt.printfln("boot to the first phase: %v clocks", booted)
	fmt.printfln("%-28s %8s %12s %10s %12s %10s %10s", "operation", "count", "clocks/op",
	             "total ms", "masked max", "masked ms", "masked at")
	// Odin pads a %Nd with zeros, so numbers are formatted first and padded as strings.
	for p, i in phases {
		if i == 0 || p.clocks == 0 {
			continue
		}
		per := p.clocks / p.count
		fmt.printfln("%-28s %8s %12s %10s %12s %10s %10s", p.name, fmt.tprint(p.count),
		             fmt.tprint(per), fmt.tprintf("%.1f", f64(p.clocks) / CLOCKS_PER_MS),
		             fmt.tprint(p.masked), fmt.tprintf("%.2f", f64(p.masked) / CLOCKS_PER_MS),
		             fmt.tprintf("%08x", p.masked_at))
	}
}
