/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package blockbench

// The block-operation bench (make bench-blocks). It is a measurement tool for tuning the
// microcode, not validation: it prints measured against target and always exits 0. It prints the
// bus-idle rows (idle.odin). Given a kernel image and the Lisp bench disk, it also prints the Lisp
// primitives' rows (lisp.odin), and given the Lisp REPL disk after them, the REPL's bus-idle row.

import "core:fmt"
import "core:os"
import "core:strings"
import "cons32:native"
import "cons32:simulator/machine"

LARGE :: 4096
SMALL_COUNTS :: [4]u32{1, 2, 32, 33}
BACKWARD :: 0x80000000
DRAW_PAGE :: 0xf0100000
SOUND_PORT :: 0xf005b004

Row :: struct {
	name:       string,
	target:     string,
	opcode:     native.Opcode,
	dst, src:   u32, // the small fixtures, kept at the addresses the old exact checks used
	reverse:    u32,
	unit_bytes: u32,
	goal:       string,
}

rows := [?]Row {
	{"MOVEW fwd", "RAM", .MOVEW, 0x8000, 0x7000, 0, 4, "<=9/unit, 1u<=70"},
	{"MOVEW bwd", "RAM", .MOVEW, 0x8000, 0x7000, BACKWARD, 4, "-"},
	{"MOVEB fwd", "RAM", .MOVEB, 0x8001, 0x7003, 0, 1, "-"},
	{"MOVEB bwd", "RAM", .MOVEB, 0x8001, 0x7003, BACKWARD, 1, "-"},
	{"FILLW", "RAM", .FILLW, 0x8000, 0x11223344, 0, 4, "<=5/unit"},
	{"FILLB", "RAM", .FILLB, 0x8001, 0x11223344, 0, 1, "-"},
	{"OUTW", "port", .OUTW, SOUND_PORT, 0x7000, 0, 4, "-"},
	{"MOVEW fwd", "draw page", .MOVEW, DRAW_PAGE, 0x7000, 0, 4, "<=10/unit"},
	{"MOVEW bwd", "draw page", .MOVEW, DRAW_PAGE, 0x7000, BACKWARD, 4, "-"},
	{"MOVEB fwd", "draw page", .MOVEB, DRAW_PAGE + 1, 0x7003, 0, 1, "-"},
	{"FILLW", "draw page", .FILLW, DRAW_PAGE, 0x11223344, 0, 4, "-"},
	{"FILLB", "draw page", .FILLB, DRAW_PAGE + 1, 0x11223344, 0, 1, "-"},
}

main :: proc() {
	system: machine.Machine
	if !machine.init(&system) {
		fmt.eprintln("Could not initialize the bench machine")
		return
	}
	defer machine.destroy(&system)
	if !enable_draw_page(&system) {
		fmt.eprintln("The 1024 x 768 draw page did not activate; draw-page rows are not valid")
	}
	fmt.printfln("%-10s %-9s %8s %8s %9s %12s %9s %9s %9s  %s", "operation", "target", "1 unit",
	             "2 units", "32 units", "33 units", "chunk/u", "4096/u", "ms/MiB", "target")
	for row in rows {
		report_row(&system, row)
	}
	report_rects(&system)
	report_idle(&system)
	if len(os.args) >= 3 {
		report_lisp(os.args[1], os.args[2])
	}
	if len(os.args) >= 4 {
		report_repl_idle(os.args[1], os.args[3])
	}
}

enable_draw_page :: proc(system: ^machine.Machine) -> bool {
	image := draw_page_image()
	defer delete(image)
	if !machine.load_native(system, image) {
		return false
	}
	result, ran := machine.run_vblanks(system, 2)
	status, _ := machine.video_peek(system, 0x0a8)
	return ran && result.state.phase == .Halted && status & 2 != 0
}

// A large run needs separate, equally aligned ranges so a move never overlaps itself.
large_operands :: proc(row: Row) -> (dst, src: u32) {
	dst, src = row.dst, row.src
	if dst < DRAW_PAGE && dst != SOUND_PORT {
		dst = 0x200000 + dst % 4
	}
	if src < 0x10000 {
		src = 0x100000 + src % 4
	}
	return
}

edge_text :: proc(spans: []u32) -> string {
	parts := make([dynamic]string, context.temp_allocator)
	for span in spans {
		append(&parts, fmt.tprint(span))
	}
	return strings.join(parts[:], "+", context.temp_allocator)
}

report_row :: proc(system: ^machine.Machine, row: Row) {
	cells: [4]string
	totals: [4]u32
	measured := [4]bool{}
	for count, index in SMALL_COUNTS {
		image := block_image(row.opcode, row.dst, row.src, count + row.reverse)
		defer delete(image)
		spans, ok := guest_spans(system, image, row.opcode)
		defer delete(spans)
		if !ok {
			cells[index] = "fault"
			continue
		}
		cells[index] = edge_text(spans[:])
		totals[index] = sum(spans[:])
		measured[index] = true
	}
	dst, src := large_operands(row)
	image := block_image(row.opcode, dst, src, LARGE + row.reverse)
	defer delete(image)
	spans, ok := guest_spans(system, image, row.opcode)
	defer delete(spans)
	host, host_ok := host_ms_per_mib(system, image, LARGE * row.unit_bytes)
	if !ok || !host_ok {
		fmt.printfln("%-10s %-9s the %d-unit run failed", row.name, row.target, LARGE)
		return
	}
	// Within a chunk, and averaged over a long block with its chunk re-dispatches.
	chunk := per_unit_text(totals[2], totals[1], measured[2] && measured[1], 30)
	marginal := per_unit_text(sum(spans[:]), totals[0], measured[0], LARGE - 1)
	fmt.printfln("%-10s %-9s %8s %8s %9s %12s %9s %9s %9s  %s", row.name, row.target,
	             cells[0], cells[1], cells[2], cells[3], chunk, marginal, fmt.tprintf("%.1f", host), row.goal)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
