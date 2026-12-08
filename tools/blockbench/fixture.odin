/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package blockbench

// Hand-packed C32N v6 fixtures: the operands of one block operation, the operation and HALT.
// Literals use the long form, so a fixture's layout does not depend on assembler relaxation.

import "cons32:native"

BUFFER_CONTROL :: 0xf005c0a4
FRAME_COUNTER :: 0xf005c008
RASTER_1024 :: 2

Builder :: struct {
	slots: [dynamic]u16,
}

lit :: proc(builder: ^Builder, value: u32) {
	with(builder, .LIT, value)
}

with :: proc(builder: ^Builder, opcode: native.Opcode, operand: u32) {
	append(&builder.slots, (u16(opcode) << 8) | 0xfe, u16(operand), u16(operand >> 16))
}

op :: proc(builder: ^Builder, opcode: native.Opcode) {
	append(&builder.slots, u16(opcode))
}

// Returns an image owned by the caller and releases the builder.
finish :: proc(builder: ^Builder) -> []byte {
	image := make([]byte, native.HEADER_BYTES + 2 * len(builder.slots))
	copy(image, native.HEADER_V6)
	for slot, index in builder.slots {
		offset := native.HEADER_BYTES + 2 * index
		image[offset] = byte(slot)
		image[offset + 1] = byte(slot >> 8)
	}
	delete(builder.slots)
	return image
}

// One operation on a count of units, with the operands in the order the instruction pops them.
block_image :: proc(opcode: native.Opcode, dst, src, count: u32) -> []byte {
	builder: Builder
	lit(&builder, dst)
	lit(&builder, src)
	lit(&builder, count)
	op(&builder, opcode)
	op(&builder, .HALT)
	return finish(&builder)
}

// Buffers the 1024 x 768 raster and waits for the vertical blank that activates it. The
// device state outlives the next load_native, so the benchmark runs this once.
draw_page_image :: proc() -> []byte {
	builder: Builder
	lit(&builder, RASTER_1024)
	lit(&builder, BUFFER_CONTROL)
	op(&builder, .STORE)
	wait := 2 * u32(len(builder.slots))
	lit(&builder, FRAME_COUNTER)
	op(&builder, .LOAD)
	with(&builder, .JZ, wait)
	op(&builder, .HALT)
	return finish(&builder)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
