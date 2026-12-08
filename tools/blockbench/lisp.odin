/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package blockbench

// The Lisp rows: the kernel boots a disk whose session is /BIN/TST/LISPBLOCK, which evaluates
// the Lisp range and rectangle primitives with interrupts off and prints its edges on the text
// console (tests/kernel/programs/lispblock.c). The bench reads them from the screen.

import "core:fmt"
import "core:os"
import "core:strconv"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

LISP_STEP_BLANKS :: 30
LISP_BLANK_LIMIT :: 3600
LISP_PREFIX :: "lisp-bench "

report_lisp :: proc(kernel_path, disk_path: string) {
	system: machine.Machine
	if !boot_disk(&system, kernel_path, disk_path) {
		return
	}
	defer machine.destroy(&system)
	for blanks := 0; blanks < LISP_BLANK_LIMIT; blanks += LISP_STEP_BLANKS {
		result, ran := machine.run_vblanks(&system, LISP_STEP_BLANKS)
		if !ran || result.state.phase == .Halted || result.state.fault != .None {
			break
		}
		if lisp_screen_has(&system, LISP_PREFIX + "done") {
			print_lisp_rows(&system)
			return
		}
	}
	fmt.eprintln("The Lisp bench session did not finish")
}

// Initializes system and boots the kernel on the disk. On success the caller destroys system.
boot_disk :: proc(system: ^machine.Machine, kernel_path, disk_path: string) -> bool {
	if !machine.init(system) {
		fmt.eprintln("Could not initialize the Lisp bench machine")
		return false
	}
	image, err := os.read_entire_file(kernel_path, context.allocator)
	defer delete(image)
	if err != nil || !machine.load_disk_file(system, disk_path) || !machine.load_native(system, image) {
		fmt.eprintfln("Could not boot %s on %s", kernel_path, disk_path)
		machine.destroy(system)
		return false
	}
	return true
}

lisp_screen_has :: proc(system: ^machine.Machine, line: string) -> bool {
	for y in 0 ..< cpu.TEXT_ROWS {
		row := machine.text_row(system, y)
		defer delete(row)
		if row == line {
			return true
		}
	}
	return false
}

// Each row is "lisp-bench NAME UNITS EDGES EMPTY": the transfer is EDGES - EMPTY.
print_lisp_rows :: proc(system: ^machine.Machine) {
	fmt.printfln("\n%-22s %6s %9s %9s %8s", "lisp primitive", "units", "edges", "call", "edges/u")
	for y in 0 ..< cpu.TEXT_ROWS {
		row := machine.text_row(system, y)
		defer delete(row)
		if !strings.has_prefix(row, LISP_PREFIX) {
			continue
		}
		fields := strings.fields(row[len(LISP_PREFIX):], context.temp_allocator)
		if len(fields) != 4 {
			continue
		}
		units, units_ok := strconv.parse_uint(fields[1])
		edges, edges_ok := strconv.parse_uint(fields[2])
		empty, empty_ok := strconv.parse_uint(fields[3])
		if !units_ok || !edges_ok || !empty_ok || units == 0 {
			fmt.println(row)
			continue
		}
		per_unit := (f64(edges) - f64(empty)) / f64(units)
		fmt.printfln("%-22s %6s %9s %9s %8s", fields[0], fields[1], fields[2], fields[3],
		             fmt.tprintf("%.2f", per_unit))
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
