/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package xchbench

// The compiled rows (ADR 0034): the same loops in C, built by cons32cc with 20 and 220
// iterations, with stack-resident locals and with --no-stack-locals. Each image runs from reset
// to its halt, and the difference of the two runs gives the cost of one unit.

import "core:fmt"
import "core:os"
import "core:path/filepath"
import "cons32:simulator/machine"

Compiled :: struct {
	name, image, unit: string,
	hand:              string, // the hand-written stack-exchange figure from the rows above
}

compiled := [?]Compiled {
	{"walk", "cc-walk", "instruction", "walk xch"},
	{"memcpy", "cc-memcpy", "word", "memcpy xch"},
	{"relocation", "cc-reloc", "entry", "relocation xch"},
	{"bitmap_has", "cc-bitmap", "call", "bitmap_has xch"},
	{"bitmap_has", "cc-bitmap-loop", "loop only", "bitmap_has loop"},
}

report_compiled :: proc(system: ^machine.Machine, directory: string) {
	fmt.printfln("%-11s %-15s %-12s %10s %10s  %s", "loop", "compiled", "per", "stack", "frame",
	             "compare with")
	for row in compiled {
		stack, stack_ok := compiled_unit(system, directory, row.image)
		frame, frame_ok := compiled_unit(system, directory, fmt.tprintf("%s-frame", row.image))
		if !stack_ok || !frame_ok {
			fmt.printfln("%-11s %-15s could not run", row.name, row.image)
			continue
		}
		fmt.printfln("%-11s %-15s %-12s %10s %10s  %s", row.name, row.image, row.unit,
		             fmt.tprintf("%.2f", stack), fmt.tprintf("%.2f", frame), row.hand)
	}
}

compiled_unit :: proc(system: ^machine.Machine, directory, image: string) -> (per: f64, ok: bool) {
	short := halt_clocks(system, directory, fmt.tprintf("%s-%d", image, SHORT_RUN)) or_return
	long := halt_clocks(system, directory, fmt.tprintf("%s-%d", image, LONG_RUN)) or_return
	return f64(long - short) / f64(LONG_RUN - SHORT_RUN), true
}

// The clocks from reset to the halt.
halt_clocks :: proc(system: ^machine.Machine, directory, name: string) -> (clocks: u64, ok: bool) {
	path, _ := filepath.join({directory, fmt.tprintf("%s.c32n", name)}, context.temp_allocator)
	image, error := os.read_entire_file(path, context.allocator)
	if error != nil || !machine.load_native(system, image) {
		return
	}
	defer delete(image)
	for _ in 0 ..< EDGE_LIMIT {
		after := machine.step_micro(system, 1).state
		if after.phase == .Halted {
			return after.clocks, true
		}
		if after.phase == .Faulted {
			return
		}
	}
	return
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
