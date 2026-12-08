/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package xchbench

// The stack-exchange bench (make bench-xch, ADR 0033). It is a measurement tool, not
// validation: it prints measured clocks beside the 2026-11-30 codegen study's figures and always
// exits 0. The loop rows run the assembled fixtures in the image directory given as the
// argument; op.odin builds the per-instruction rows.

import "core:fmt"
import "core:os"
import "core:path/filepath"
import "cons32:simulator/machine"

EDGE_LIMIT :: 50_000_000
// The first instruction of every fixture is LIT.long N; its operand follows the header and
// the two-byte long prefix.
COUNT_OFFSET :: 8 + 2
SHORT_RUN :: 20
LONG_RUN :: 220

Loop :: struct {
	name, variant, image: string,
	unit:                 string,
	study_today:          string,
	study_estimate:       string,
}

loops := [?]Loop {
	{"walk", "today", "walk-today", "instruction", "66", "-"},
	{"walk", "xch", "walk-xch", "instruction", "-", "43-45"},
	{"memcpy", "today", "memcpy-today", "word", "62", "-"},
	{"memcpy", "xch", "memcpy-xch", "word", "-", "30-40"},
	{"relocation", "today", "reloc-today", "entry", "321 body", "-"},
	{"relocation", "xch", "reloc-xch", "entry", "-", "about 160 less"},
	{"bitmap_has", "today", "bitmap-today", "call", "84 + loop", "-"},
	{"bitmap_has", "xch", "bitmap-xch", "call", "-", "-"},
	{"bitmap_has", "inline", "bitmap-inline", "call", "-", "20 + loop"},
	{"bitmap_has", "loop", "bitmap-loop", "call", "-", "-"},
}

main :: proc() {
	if len(os.args) < 2 {
		fmt.eprintln("Usage: cons32-xchbench IMAGE_DIRECTORY")
		return
	}
	system: machine.Machine
	if !machine.init(&system) {
		fmt.eprintln("Could not initialize the bench machine")
		return
	}
	defer machine.destroy(&system)

	fmt.printfln("%-11s %-7s %-12s %10s %10s  %s", "loop", "code", "per", "measured", "study",
	             "study estimate")
	for loop in loops {
		report_loop(&system, os.args[1], loop)
	}
	fmt.println()
	report_compiled(&system, os.args[1])
	fmt.println()
	report_ops(&system)
}

report_loop :: proc(system: ^machine.Machine, directory: string, loop: Loop) {
	path, _ := filepath.join({directory, fmt.tprintf("%s.c32n", loop.image)}, context.temp_allocator)
	image, error := os.read_entire_file(path, context.allocator)
	if error != nil {
		fmt.printfln("%-11s %-7s could not read %s", loop.name, loop.variant, path)
		return
	}
	defer delete(image)
	short, short_ok := marked_span(system, patched(image, SHORT_RUN))
	long, long_ok := marked_span(system, patched(image, LONG_RUN))
	if !short_ok || !long_ok {
		fmt.printfln("%-11s %-7s did not halt", loop.name, loop.variant)
		return
	}
	per := f64(long - short) / f64(LONG_RUN - SHORT_RUN)
	fmt.printfln("%-11s %-7s %-12s %10s %10s  %s", loop.name, loop.variant, loop.unit,
	             fmt.tprintf("%.2f", per), loop.study_today, loop.study_estimate)
}

patched :: proc(image: []byte, count: u32) -> []byte {
	image[COUNT_OFFSET] = byte(count)
	image[COUNT_OFFSET + 1] = byte(count >> 8)
	image[COUNT_OFFSET + 2] = byte(count >> 16)
	image[COUNT_OFFSET + 3] = byte(count >> 24)
	return image
}

// The clocks from the dispatch of the first NOP to the dispatch of the second.
marked_span :: proc(system: ^machine.Machine, image: []byte) -> (span: u64, ok: bool) {
	if !machine.load_native(system, image) {
		return
	}
	before := machine.inspect(system)
	start: u64
	marks := 0
	for _ in 0 ..< EDGE_LIMIT {
		after := machine.step_micro(system, 1).state
		if after.native.dispatches != before.native.dispatches && after.native.ir == NOP {
			marks += 1
			if marks == 1 {
				start = after.clocks
			} else {
				span = after.clocks - start
			}
		}
		if after.phase == .Halted {
			return span, marks == 2
		}
		if after.phase == .Faulted {
			return
		}
		before = after
	}
	return
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
