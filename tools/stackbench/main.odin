/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package stackbench

// The stack bench (make bench-stacks, ADR 0034): the high-water mark of every data and return
// stack a kernel image uses, so the sizes of the trap stack and the task slots can be checked
// against what compiled code needs with its locals on the data stack. Each image runs edge by
// edge to its halt or an edge budget; at every edge the stack pointers are compared with the
// limit and base registers of the stack they are in. A measurement, in no test target, that
// always exits 0.

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

EDGE_LIMIT :: 1_500_000_000

Mark :: struct {
	limit, base, low: u32,
}

main :: proc() {
	if len(os.args) < 2 {
		fmt.eprintln("Usage: cons32-stackbench IMAGE[:DISK]...")
		return
	}
	for arg in os.args[1:] {
		report(arg)
	}
}

report :: proc(arg: string) {
	parts := strings.split(arg, ":", context.temp_allocator)
	system: machine.Machine
	if !machine.init(&system) {
		return
	}
	defer machine.destroy(&system)
	image, err := os.read_entire_file(parts[0], context.allocator)
	defer delete(image)
	if err != nil || (len(parts) > 1 && !machine.load_disk_file(&system, parts[1])) ||
	   !machine.load_native(&system, image) {
		fmt.printfln("%s: could not load", arg)
		return
	}
	data, ret: map[u32]Mark
	defer delete(data)
	defer delete(ret)
	edges := run(&system, &data, &ret)
	fmt.printfln("%s: %d edges", arg, edges)
	print_marks("data", data)
	print_marks("return", ret)
}

run :: proc(system: ^machine.Machine, data, ret: ^map[u32]Mark) -> (edges: u64) {
	state := system.cpu_state
	for edges < EDGE_LIMIT {
		ran, retired: u32
		event := cpu.cons32_machine_run(state, &system.ram[0], &system.rom[0], system.ram_bytes,
		                                &system.devices[0], 1, 0, &ran, &retired)
		edges += u64(ran)
		if cpu.cons32_cpu_observe(state, .Native_Mode) != 0 {
			note(data, observe(state, .DS_Limit), observe(state, .DS_Base), observe(state, .DSP))
			note(ret, observe(state, .RS_Limit), observe(state, .RS_Base), observe(state, .RSP))
		}
		if event == .Trapped || cpu.Phase(cpu.cons32_cpu_observe(state, .Phase)) == .Halted {
			return
		}
	}
	return
}

observe :: proc(state: rawptr, signal: cpu.Signal) -> u32 {
	return u32(cpu.cons32_cpu_observe(state, signal))
}

note :: proc(marks: ^map[u32]Mark, limit, base, pointer: u32) {
	if pointer < limit || pointer > base || base <= limit {
		return // a stack switch in progress
	}
	mark, found := marks[base]
	if !found {
		mark = Mark{limit, base, base}
	}
	mark.low = min(mark.low, pointer)
	marks[base] = mark
}

SLOT_WORDS :: 0x4000 / 4

// The trap stack and the boot stack one row each, then the 16 KiB task slots as their count, the
// deepest slot and the median, since the kernel tests deliberately fill some slots to the limit.
print_marks :: proc(kind: string, marks: map[u32]Mark) {
	bases, _ := slice.map_keys(marks, context.temp_allocator)
	slice.sort(bases)
	peaks := make([dynamic]u32, context.temp_allocator)
	deepest: Mark
	for base in bases {
		mark := marks[base]
		size := (mark.base - mark.limit) / 4
		peak := (mark.base - mark.low) / 4
		if size != SLOT_WORDS {
			fmt.printfln("  %-6s stack %08X-%08X  %6d words, peak %5d words (%.1f%%)", kind, mark.limit,
			             mark.base, size, peak, 100 * f64(peak) / f64(size))
			continue
		}
		append(&peaks, peak)
		if peak >= (deepest.base - deepest.low) / 4 {
			deepest = mark
		}
	}
	if len(peaks) == 0 {
		return
	}
	slice.sort(peaks[:])
	fmt.printfln("  %-6s slots: %d used of %d words, peak %d (slot at %08X), median %d", kind, len(peaks),
	             SLOT_WORDS, (deepest.base - deepest.low) / 4, deepest.limit, peaks[len(peaks) / 2])
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
