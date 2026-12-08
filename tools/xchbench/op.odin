/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package xchbench

// Per-instruction rows: a straight run of one operation between two NOPs, against the same run
// with no operation, on a stack prepared for it.

import "core:fmt"
import "cons32:native"
import "cons32:simulator/machine"

NOP :: u32(native.Opcode.NOP)
RUN :: 64

// The operand of a LIT row that stands for LIT.long: the extension that marks a wide literal.
LONG_LIT :: 0xfe

Builder :: struct {
	slots: [dynamic]u16,
}

lit :: proc(builder: ^Builder, value: u32) {
	append(&builder.slots, (u16(native.Opcode.LIT) << 8) | 0xfe, u16(value), u16(value >> 16))
}

short :: proc(builder: ^Builder, opcode: native.Opcode, extension: u32 = 0) {
	append(&builder.slots, u16(opcode) | u16(extension) << 8)
}

Op_Row :: struct {
	name:    string,
	entries: int, // pushed before the run
	dropped: int, // then dropped, so the deeper entries are in RAM
	frame:   bool, // ENTER 8 first, for LDL and STL
	body:    []native.Opcode,
	depths:  []u32, // the operands of body, 0 for an operation without one
	expect:  string,
}

op_rows := [?]Op_Row {
	{"SWAP", 2, 0, false, {.SWAP}, {0}, "1 (was 3)"},
	{"XCH 1", 2, 0, false, {.XCH}, {1}, "1-3"},
	{"XCH 5", 8, 0, false, {.XCH}, {5}, "1-3"},
	{"XCH 62, 64 on chip", 64, 0, false, {.XCH}, {62}, "1-3"},
	{"PICK 5 + PUT 6", 8, 0, false, {.PICK, .PUT}, {5, 6}, "2-4"},
	{"PICK 5 + DROP", 8, 0, false, {.PICK, .DROP}, {5, 0}, "2-3 (PICK was 10.9)"},
	{"LDL + STL", 0, 0, true, {.LDL, .STL}, {0, 0}, "9.1 measured in the study"},
	{"PICK 70 + DROP, far", 72, 0, false, {.PICK, .DROP}, {70, 0}, "about 11 + 1"},
	{"XCH 70 twice, far", 72, 0, false, {.XCH, .XCH}, {70, 70}, "-"},
	{"DROP", 64, 0, false, {.DROP}, {0}, "1, the baseline of the LIT rows"},
	{"LIT short + DROP", 0, 0, false, {.LIT, .DROP}, {1, 0}, "LIT is this less the DROP row"},
	{"LIT.long + DROP", 0, 0, false, {.LIT, .DROP}, {LONG_LIT, 0}, "odd half-word: 1 slot before"},
	{"LIT.long + DROP, even", 1, 0, false, {.LIT, .DROP}, {LONG_LIT, 0}, "4 slots before"},
	// A LIT.long among short operations (DUP and DROP, 1 clock each), at either half-word, against
	// a short LIT and a PICK in its place: the rows of compiler/ssa_cost.c.
	{"LIT.long + 5 short, even", 1, 0, false, {.LIT, .DROP, .DUP, .DROP, .DUP, .DROP},
	 {LONG_LIT, 0, 0, 0, 0, 0}, "compiler/ssa_cost.c"},
	{"LIT.long + 5 short, odd", 2, 0, false, {.LIT, .DROP, .DUP, .DROP, .DUP, .DROP},
	 {LONG_LIT, 0, 0, 0, 0, 0}, "compiler/ssa_cost.c"},
	{"LIT short + 5 short", 1, 0, false, {.LIT, .DROP, .DUP, .DROP, .DUP, .DROP},
	 {1, 0, 0, 0, 0, 0}, "compiler/ssa_cost.c"},
	{"PICK 1 + 5 short", 2, 0, false, {.PICK, .DROP, .DUP, .DROP, .DUP, .DROP},
	 {1, 0, 0, 0, 0, 0}, "compiler/ssa_cost.c"},
	// The same after LDL and STL, which leave the fetch time to fill its queue.
	{"LIT.long + DROP, LDL, STL, even", 0, 0, true, {.LIT, .DROP, .LDL, .STL}, {LONG_LIT, 0, 0, 0},
	 "compiler/ssa_cost.c"},
	{"LIT.long + DROP, LDL, STL, odd", 1, 0, true, {.LIT, .DROP, .LDL, .STL}, {LONG_LIT, 0, 0, 0},
	 "compiler/ssa_cost.c"},
	{"LIT short + DROP, LDL, STL", 0, 0, true, {.LIT, .DROP, .LDL, .STL}, {1, 0, 0, 0},
	 "compiler/ssa_cost.c"},
}

report_ops :: proc(system: ^machine.Machine) {
	fmt.printfln("%-32s %10s  %s", "operation", "clocks", "assumed in the study")
	for row in op_rows {
		with_run, ok_run := marked_span(system, op_image(row, RUN))
		without, ok_empty := marked_span(system, op_image(row, 0))
		if !ok_run || !ok_empty {
			fmt.printfln("%-32s did not halt", row.name)
			continue
		}
		per := fmt.tprintf("%.2f", f64(with_run - without) / RUN)
		fmt.printfln("%-32s %10s  %s", row.name, per, row.expect)
	}
	single, ok_single := marked_span(system, refill_image(true))
	none, ok_none := marked_span(system, refill_image(false))
	if ok_single && ok_none {
		fmt.printfln("%-32s %10s  %s", "XCH 7, 4 on chip", fmt.tprintf("%d", single - none),
		             "1 plus 3 per entry filled")
	}
}

op_image :: proc(row: Op_Row, runs: int) -> []byte {
	builder: Builder
	if row.frame {
		short(&builder, .ENTER, 2)
	}
	for index in 0 ..< row.entries {
		lit(&builder, u32(index))
	}
	for _ in 0 ..< row.dropped {
		short(&builder, .DROP)
	}
	short(&builder, .NOP)
	for _ in 0 ..< runs {
		for opcode, index in row.body {
			if opcode == .LIT && row.depths[index] == LONG_LIT {
				lit(&builder, 1)
				continue
			}
			short(&builder, opcode, row.depths[index])
		}
	}
	short(&builder, .NOP)
	short(&builder, .HALT)
	return finish(&builder)
}

// One XCH 7 with 70 pushed and 60 dropped: TOS to depth 3 on chip, depths 4 to 7 in RAM.
refill_image :: proc(exchange: bool) -> []byte {
	builder: Builder
	for index in 0 ..< 70 {
		lit(&builder, u32(index))
	}
	for _ in 0 ..< 60 {
		short(&builder, .DROP)
	}
	short(&builder, .NOP)
	if exchange {
		short(&builder, .XCH, 7)
	}
	short(&builder, .NOP)
	short(&builder, .HALT)
	return finish(&builder)
}

// The image is kept for the bench run, which the caller's temp allocator releases.
finish :: proc(builder: ^Builder) -> []byte {
	image := make([]byte, native.HEADER_BYTES + 2 * len(builder.slots), context.temp_allocator)
	copy(image, native.HEADER_V6)
	for slot, index in builder.slots {
		offset := native.HEADER_BYTES + 2 * index
		image[offset] = byte(slot)
		image[offset + 1] = byte(slot >> 8)
	}
	delete(builder.slots)
	return image
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
