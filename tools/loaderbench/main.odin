/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package loaderbench

// The loader benchmark (make bench-loader). It runs build/kernel-loader-bench.c32n, whose
// KernelMain (tests/kernel/loader_bench.c) checks two embedded program objects with elf_parse and
// writes each check's phase number to a RAM word first. The machine runs one clock edge at a
// time, so each phase's clocks are exact. It reports clocks in all, clocks per .text byte and
// milliseconds at the nominal 16 MHz. A measurement, never a test.

import "core:encoding/endian"
import "core:fmt"
import "core:os"

import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

PHASE_WORD :: 0x1100
RESULT_WORDS :: 0x1110
PASSED :: 0x600d
PHASES :: 3
CLOCKS_PER_MS :: 16_000
EDGE_LIMIT :: u64(4_000_000_000)

names := [PHASES]string{"boot and setup", "DUEL (Robo-Soccer)", "HELLO (test program)"}
clocks: [PHASES]u64
booted: u64 // the clock at which the first check starts

main :: proc() {
	if len(os.args) != 2 {
		fmt.eprintln("Usage: cons32-loaderbench KERNEL-LOADER-BENCH.c32n")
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
		fmt.eprintln("Could not load the loader benchmark")
		os.exit(2)
	}
	defer machine.destroy(&system)
	if !run(&system) || !report(&system) {
		os.exit(1)
	}
}

word :: proc(system: ^machine.Machine, address: int) -> u32 {
	value, _ := endian.get_u32(system.ram[address:][:4], .Little)
	return value
}

phase_of :: proc(system: ^machine.Machine) -> int {
	value := word(system, PHASE_WORD)
	return int(value) if value < PHASES else 0
}

// Runs the guest to its halt, an edge at a time, charging each edge to the phase it ran in.
run :: proc(system: ^machine.Machine) -> bool {
	state := system.cpu_state
	current := phase_of(system)
	edges: u64
	for edges < EDGE_LIMIT {
		ran, retired: u32
		event := cpu.cons32_machine_run(
			state, &system.ram[0], &system.rom[0], system.ram_bytes, &system.devices[0], 1, 0,
			&ran, &retired,
		)
		edges += u64(ran)
		clocks[current] += u64(ran)
		next := phase_of(system)
		if current == 0 && next == 1 && booted == 0 {
			booted = cpu.cons32_cpu_observe(state, .Clocks)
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

report :: proc(system: ^machine.Machine) -> bool {
	fmt.printfln("boot to the first check: %v clocks", booted)
	fmt.printfln("%-22s %10s %12s %12s %10s", "object", ".text", "clocks", "clocks/byte", "ms")
	for i in 1 ..< PHASES {
		text := word(system, RESULT_WORDS + 8 * i)
		result := word(system, RESULT_WORDS + 8 * i + 4)
		if result != 0 || text == 0 {
			fmt.eprintfln("%s was refused with %v", names[i], i32(result))
			return false
		}
		// Odin pads a %Nd with zeros, so numbers are formatted first and padded as strings.
		fmt.printfln("%-22s %10s %12s %12s %10s", names[i], fmt.tprint(text), fmt.tprint(clocks[i]),
		             fmt.tprintf("%.1f", f64(clocks[i]) / f64(text)),
		             fmt.tprintf("%.1f", f64(clocks[i]) / CLOCKS_PER_MS))
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
