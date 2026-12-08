/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package blockbench

// Rectangle rows of the bench: MOVER, FILLR and MOVEK (ADR 0029 §2). A fixture carries its
// 8-word descriptor after HALT, so every run starts from the same descriptor.

import "core:fmt"
import "cons32:native"
import "cons32:simulator/machine"

RECT_SOURCE :: 0x100000
RECT_RAM :: 0x200000
GRAPHICS_SOURCE :: 0xf0180000 // in the draw page, below the destination rows
SCREEN :: 1024

Rect_Row :: struct {
	name, target: string,
	opcode:       native.Opcode,
	dst:          u32,
	unit:         u32, // bytes a transfer moves
	chunk:        u32, // transfers a chunk makes
	key:          u32,
	goal:         string,
}

rect_rows := [?]Rect_Row {
	{"MOVER w", "RAM", .MOVER, RECT_RAM, 4, 32, 0, "-"},
	{"MOVER b", "RAM", .MOVER, RECT_RAM + 1, 1, 32, 0, "-"},
	{"FILLR w", "RAM", .FILLR, RECT_RAM, 4, 32, 0, "-"},
	{"FILLR b", "RAM", .FILLR, RECT_RAM + 1, 1, 32, 0, "-"},
	{"MOVEK", "RAM", .MOVEK, RECT_RAM + 1, 1, 64, 0xff, "-"},
	{"MOVER w", "draw page", .MOVER, DRAW_PAGE, 4, 32, 0, "-"},
	{"MOVER b", "draw page", .MOVER, DRAW_PAGE + 1, 1, 32, 0, "-"},
	{"FILLR w", "draw page", .FILLR, DRAW_PAGE, 4, 32, 0, "-"},
	{"FILLR b", "draw page", .FILLR, DRAW_PAGE + 1, 1, 32, 0, "-"},
	{"MOVEK", "draw page", .MOVEK, DRAW_PAGE + 1, 1, 64, 0xff, "<=10/byte"},
}

Rect_Case :: struct {
	name, target: string,
	opcode:       native.Opcode,
	dst, src:     u32,
	width, rows:  u32,
	dst_stride:   u32,
	key:          u32,
	goal:         string,
	src_stride:   u32, // 0: packed at the width
}

// Whole rectangles. The narrow ones give a chunk its most row steps and so the longest spans,
// the most of all when the source is graphics memory too and every access is checked.
rect_cases := [?]Rect_Case {
	{"MOVER", "draw page", .MOVER, DRAW_PAGE, RECT_SOURCE, 320, 240, SCREEN, 0, "<=200000", 0},
	{"MOVER", "RAM", .MOVER, RECT_RAM, RECT_SOURCE, 320, 240, SCREEN, 0, "-", 0},
	{"FILLR", "draw page", .FILLR, DRAW_PAGE, 0x5a, 320, 240, SCREEN, 0, "-", 0},
	{"MOVEK", "draw page", .MOVEK, DRAW_PAGE, RECT_SOURCE, 320, 240, SCREEN, 0xff, "-", 0},
	{"MOVER 4x200", "draw page", .MOVER, DRAW_PAGE, RECT_SOURCE, 4, 200, SCREEN, 0, "span<=937", 0},
	{"MOVER 1x200", "draw page", .MOVER, DRAW_PAGE + 1, RECT_SOURCE, 1, 200, SCREEN, 0, "span<=937", 0},
	{"MOVER 1x200", "page>page", .MOVER, DRAW_PAGE + 1, GRAPHICS_SOURCE, 1, 200, SCREEN, 0, "span<=937", 0},
	{"MOVEK 8x200", "draw page", .MOVEK, DRAW_PAGE + 1, RECT_SOURCE, 8, 200, SCREEN, 0xff, "span<=937", 0},
	{"MOVEK 8x200", "page>page", .MOVEK, DRAW_PAGE + 1, GRAPHICS_SOURCE, 8, 200, SCREEN, 0xff, "span<=937", 0},
	// Worst cases for the first chunk: the wide-product check, the exact overlap check and a
	// chunk end inside the first chunk's rows.
	{"MOVEK 8x12 w", "page>page", .MOVEK, DRAW_PAGE + 1, 0xf01b8000, 8, 12, 0x10000, 0xff, "span<=937", 0},
	{"MOVEK 8x8 w", "page", .MOVEK, DRAW_PAGE + 1, RECT_SOURCE, 8, 8, 0x10000, 0xff, "span<=937", 0x10000},
	{"MOVER 1x65537", "page>page", .MOVER, DRAW_PAGE + 1, GRAPHICS_SOURCE, 1, 65537, 4, 0, "span<=937", 0},
	{"MOVER 8x200 =", "page>page", .MOVER, DRAW_PAGE + 8, DRAW_PAGE, 8, 200, SCREEN, 0, "span<=937", SCREEN},
	{"MOVEK 8x200 =", "page>page", .MOVEK, DRAW_PAGE + 8, DRAW_PAGE, 8, 200, SCREEN, 0xff, "span<=937", SCREEN},
	{"MOVEK 64x8 =w", "page>page", .MOVEK, DRAW_PAGE + 64, DRAW_PAGE, 64, 8, 0x10000, 0xff, "span<=937", 0x10000},
	{"MOVER 128x8 =w", "page>page", .MOVER, DRAW_PAGE + 128, DRAW_PAGE, 128, 8, 0x10000, 0, "span<=937", 0x10000},
	{"MOVER 320x8 =", "page>page", .MOVER, DRAW_PAGE + 640, DRAW_PAGE, 320, 8, SCREEN, 0, "span<=937", SCREEN},
}

// LIT desc, the operation and HALT, then the descriptor on the next aligned word. The source
// rows are packed at the width. FILLR fills with 0x5A.
rect_image :: proc(opcode: native.Opcode, dst, src, width, rows, dst_stride, key: u32, src_stride: u32 = 0) -> []byte {
	builder: Builder
	lit(&builder, 0)
	op(&builder, opcode)
	op(&builder, .HALT)
	for len(builder.slots) % 2 != 0 {
		op(&builder, .HALT)
	}
	desc := 2 * u32(len(builder.slots))
	builder.slots[1], builder.slots[2] = u16(desc), u16(desc >> 16)
	source_stride := src_stride if src_stride != 0 else width
	for word in ([8]u32{dst, src, dst_stride, source_stride, width, rows, 0, key}) {
		append(&builder.slots, u16(word), u16(word >> 16))
	}
	return finish(&builder)
}

report_rects :: proc(system: ^machine.Machine) {
	fmt.println()
	fmt.printfln("%-12s %-9s %8s %8s %9s %12s %9s  %s", "rectangle", "target", "1 unit", "2 units",
	             "chunk", "chunk + 1", "chunk/u", "target")
	for row in rect_rows {
		report_rect_row(system, row)
	}
	fmt.println()
	fmt.printfln("%-12s %-9s %9s %8s %9s %9s %9s  %s", "rectangle", "target", "edges", "edges/B",
	             "first", "max span", "ms/MiB", "target")
	for entry in rect_cases {
		report_rect_case(system, entry)
	}
}

// One row of 1, 2, a chunk and a chunk plus one units. The per-unit figure compares a full
// chunk with a half one, both wide enough to take whole-width chunks.
report_rect_row :: proc(system: ^machine.Machine, row: Rect_Row) {
	counts := [5]u32{1, 2, row.chunk, row.chunk + 1, row.chunk / 2}
	cells: [5]string
	totals: [5]u32
	measured := [5]bool{}
	for count, index in counts {
		width := count * row.unit
		src := u32(RECT_SOURCE) if row.opcode != .FILLR else 0x5a
		image := rect_image(row.opcode, row.dst, src, width, 1, width, row.key)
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
	per_unit := per_unit_text(totals[2], totals[4], measured[2] && measured[4], f64(row.chunk - row.chunk / 2))
	fmt.printfln("%-12s %-9s %8s %8s %9s %12s %9s  %s", row.name, row.target, cells[0], cells[1],
	             cells[2], cells[3], per_unit, row.goal)
}

report_rect_case :: proc(system: ^machine.Machine, entry: Rect_Case) {
	image := rect_image(entry.opcode, entry.dst, entry.src, entry.width, entry.rows, entry.dst_stride,
	                    entry.key, entry.src_stride)
	defer delete(image)
	spans, ok := guest_spans(system, image, entry.opcode)
	defer delete(spans)
	bytes := entry.width * entry.rows
	host, host_ok := host_ms_per_mib(system, image, bytes)
	if !ok || !host_ok {
		fmt.printfln("%-12s %-9s the run failed", entry.name, entry.target)
		return
	}
	longest: u32
	for span in spans {
		longest = max(longest, span)
	}
	total := sum(spans[:])
	fmt.printfln("%-12s %-9s %9s %8s %9s %9s %9s  %s", entry.name, entry.target, fmt.tprint(total),
	             fmt.tprintf("%.2f", f64(total) / f64(bytes)), fmt.tprint(spans[0]), fmt.tprint(longest),
	             fmt.tprintf("%.1f", host), entry.goal)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
