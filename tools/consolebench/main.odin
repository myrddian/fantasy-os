/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package consolebench

// The console benchmark (make bench-console). It runs build/kernel-console-bench.c32n, whose
// KernelMain (tests/kernel/console_bench.c, with the lending phases of console_bench_hold.c, the
// console switching phases of console_bench_switch.c and the scene lease phases of
// console_bench_scene.c, and the chained-span phases of console_bench_chain.c) runs
// each console operation a fixed number of times and writes the phase's number to a RAM word
// first. The machine runs one clock edge at a time, so each phase's clocks are exact, and so is
// the longest span in it with interrupts off, with the NPC MASKED_SAMPLE clocks into it (0 for a
// shorter one), to find its code in the kernel's symbols. Times are given in clocks and in
// milliseconds at the nominal 16 MHz. An optional second argument, a clock count, also prints every
// masked span at least that long, with its phase and its NPC every TRACE_STEP clocks, to attribute
// a chained span to the code that ran in it. The input phases ask the host for real FIFO events:
// INPUT_TAG plus a count at INPUT_COUNT_WORD and their address at INPUT_LIST_WORD, which it pushes
// to the input FIFO once INPUT_DELAY_WORD's clocks have passed, and answers by clearing the
// count. The tag keeps boot's use of the word from reading as a request.

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import "core:strconv"

import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

PHASE_WORD :: 0x1100
INPUT_COUNT_WORD :: 0x1104
INPUT_LIST_WORD :: 0x1108
INPUT_DELAY_WORD :: 0x110c
INPUT_MOST :: 32 // the FIFO's capacity
INPUT_TAG :: 0x1a5e_0000
INPUT_TAG_MASK :: 0xffff_0000
PASSED :: 0x600d
PHASES :: 44
CLOCKS_PER_MS :: 16_000
EDGE_LIMIT :: u64(4_000_000_000)
MASKED_SAMPLE :: 3000 // clocks into a masked span at which its NPC is sampled, past kernel_lock
TRACE_STEP :: 250
TRACE_SAMPLES :: 80

Phase :: struct {
	name:      string,
	count:     u64,
	clocks:    u64,
	masked:    u64, // the longest span with interrupts off
	masked_at: u32, // an NPC inside that span, MASKED_SAMPLE clocks in, to find its code
}

booted: u64 // the clock at which the first phase starts, after boot and a clear
trace_from: u64 // 0, or the shortest masked span that is printed
trace: [TRACE_SAMPLES]u32
traced: int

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
	{"puts, tick landed (G1-R23)", 40, 0, 0, 0},
	{"Print, tick landed", 64, 0, 0, 0},
	{"puts, console-show tick", 40, 0, 0, 0},
	{"Print, console-show tick", 64, 0, 0, 0},
	{"borrow, tick landed", 32, 0, 0, 0},
	{"Print, show other console tick", 64, 0, 0, 0},
	{"Print, tick after a show", 64, 0, 0, 0},
	{"input FIFO full, 32 events", 40, 0, 0, 0},
	{"6-key burst, no owner, tick", 32, 0, 0, 0},
	{"6-key burst over graphics", 32, 0, 0, 0},
	{"12-event burst, show tick", 32, 0, 0, 0},
	{"Print + burst + show tick", 64, 0, 0, 0},
	{"burst, F12 over borrower, tick", 32, 0, 0, 0},
	{"burst, F1 over borrower, tick", 32, 0, 0, 0},
}

input_due: u64 // the clock at which a waiting request is pushed, 0 for none

main :: proc() {
	if len(os.args) != 2 && len(os.args) != 3 {
		fmt.eprintln("Usage: cons32-consolebench KERNEL-CONSOLE-BENCH.c32n [TRACE-CLOCKS]")
		os.exit(2)
	}
	if len(os.args) == 3 {
		value, ok := strconv.parse_u64(os.args[2])
		if !ok || value == 0 {
			fmt.eprintln("TRACE-CLOCKS must be a positive clock count")
			os.exit(2)
		}
		trace_from = value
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
	traffic: Stack_Traffic
	if !run(&system, &traffic) {
		os.exit(1)
	}
	report(traffic)
}

// Pushes the events the guest asks for, if it asks, and clears its count.
serve_input :: proc(system: ^machine.Machine, now: u64) {
	word, _ := endian.get_u32(system.ram[INPUT_COUNT_WORD:][:4], .Little)
	if word & INPUT_TAG_MASK != INPUT_TAG {
		return
	}
	if input_due == 0 {
		delay, _ := endian.get_u32(system.ram[INPUT_DELAY_WORD:][:4], .Little)
		input_due = now + u64(delay) + 1
	}
	if now < input_due {
		return
	}
	input_due = 0
	count := word & ~u32(INPUT_TAG_MASK)
	list, _ := endian.get_u32(system.ram[INPUT_LIST_WORD:][:4], .Little)
	for i in 0 ..< min(count, INPUT_MOST) {
		at := int(list) + 4 * int(i)
		if at + 4 <= len(system.ram) {
			event, _ := endian.get_u32(system.ram[at:][:4], .Little)
			machine.push_input(system, event)
		}
	}
	endian.put_u32(system.ram[INPUT_COUNT_WORD:][:4], .Little, 0)
}

phase_of :: proc(system: ^machine.Machine) -> int {
	value, _ := endian.get_u32(system.ram[PHASE_WORD:][:4], .Little)
	return int(value) if value < PHASES else 0
}

benchmark_passed :: proc(state: rawptr, event: cpu.Event) -> bool {
	tos := cpu.cons32_cpu_observe(state, .TOS)
	if event == .Trapped || tos != PASSED {
		fmt.eprintfln("The benchmark stopped with %v and TOS %x", event, tos)
		return false
	}
	if booted == 0 {
		fmt.eprintln("The benchmark halted before phase 1")
		return false
	}
	return true
}

// Runs the guest to its halt, an edge at a time, charging each edge to the phase it ran in.
run :: proc(system: ^machine.Machine, traffic: ^Stack_Traffic) -> bool {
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
			masked, masked_from, masked_pc, traced = true, now, 0, 0
		} else if !ie && masked_pc == 0 && now - masked_from >= MASKED_SAMPLE {
			masked_pc = u32(cpu.cons32_cpu_observe(state, .NPC))
		}
		if !ie && trace_from != 0 && traced < TRACE_SAMPLES &&
		   now - masked_from >= u64(traced) * TRACE_STEP {
			trace[traced] = u32(cpu.cons32_cpu_observe(state, .NPC))
			traced += 1
		}
		if ie && masked {
			masked = false
			if trace_from != 0 && now - masked_from >= trace_from {
				print_trace(current, now - masked_from)
			}
			if now - masked_from > phases[current].masked {
				phases[current].masked = now - masked_from
				phases[current].masked_at = masked_pc
			}
		}
		serve_input(system, now)
		next := phase_of(system)
		phases[current].clocks += u64(clocks)
		if current == 0 && next == 1 && booted == 0 {
			booted = now
			traffic.buffered = cpu.cons32_cpu_observe(state, .Buffered)
		} else if booted != 0 && clocks != 0 {
			buffered := cpu.cons32_cpu_observe(state, .Buffered)
			count_stack_edge(traffic, buffered, retired)
		}
		current = next
		if event == .Idle || event == .Trapped {
			return benchmark_passed(state, event)
		}
	}
	fmt.eprintln("The benchmark did not halt")
	return false
}

print_trace :: proc(phase: int, span: u64) {
	fmt.printf("span phase %d clocks %d:", phase, span)
	for i in 0 ..< traced {
		fmt.printf(" %08x", trace[i])
	}
	fmt.println()
}

report :: proc(traffic: Stack_Traffic) {
	fmt.printfln("boot to the first phase: %v clocks", booted)
	fmt.printfln("phase 1 through halt: %d clocks, %d stack entries spilled, %d filled",
	             traffic.clocks, traffic.spills, traffic.fills)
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
