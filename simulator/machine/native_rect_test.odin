/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:slice"
import "core:testing"
import cpu "cons32:simulator/bindings"

// The rectangle operations MOVER, FILLR and MOVEK (ADR 0029 §2, spec/isa/native-v6.md).
// Behaviour only: results, faults and memory. The bench measures edge counts.
@(private)
MOVER :: u32(0x46)
@(private)
FILLR :: u32(0x47)
@(private)
MOVEK :: u32(0x48)
@(private)
RECT_DESC :: u32(0x6000)
@(private)
RECT_SOURCE :: u32(0x100000)
@(private)
RECT_TARGET :: u32(0x200000)

// The eight descriptor words, in descriptor order.
@(private)
Rect :: struct {
	dst, src, dst_stride, src_stride, width, rows, done, key: u32,
}

@(private)
put_word :: proc(memory: []u8, address, value: u32) {
	for lane in u32(0)..<4 {
		memory[address + lane] = u8(value >> (8 * lane))
	}
}

@(private)
put_rect :: proc(memory: []u8, address: u32, rect: Rect) {
	words := [8]u32{rect.dst, rect.src, rect.dst_stride, rect.src_stride, rect.width, rect.rows,
		rect.done, rect.key}
	for word, index in words {
		put_word(memory, address + 4 * u32(index), word)
	}
}

// Fills both rectangle areas with distinct patterns, including bytes equal to zero.
@(private)
rect_patterns :: proc(memory: []u8) {
	for index in 0..<0x80000 {
		memory[RECT_SOURCE + u32(index)] = u8(index % 7 == 0 ? 0 : 29 * index + 3)
		memory[RECT_TARGET + u32(index)] = u8(13 * index + 101)
	}
}

// What the operation does to memory, from the descriptor's next unit to the last row.
@(private)
reference_rect :: proc(memory: []u8, opcode: u32, rect: Rect) {
	row_dst := rect.dst - rect.done
	row_src := rect.src - rect.done
	for row in u32(0)..<rect.rows {
		first := rect.done if row == 0 else 0
		for x in first..<rect.width {
			d := row_dst + row * rect.dst_stride + x
			s := row_src + row * rect.src_stride + x
			switch opcode {
			case FILLR:
				memory[d] = u8(rect.src)
			case MOVER:
				memory[d] = memory[s]
			case MOVEK:
				if memory[s] != u8(rect.key) {
					memory[d] = memory[s]
				}
			}
		}
	}
}

// Runs `LIT desc; op; record; HALT` on a fresh machine and compares all of RAM.
@(private)
expect_rect_result :: proc(t: ^testing.T, opcode: u32, rect: Rect, loc := #caller_location) {
	system: Machine
	if !testing.expect(t, init(&system), loc = loc) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	lit(&b, RECT_DESC)
	op(&b, Opcode_Name(opcode))
	record(&b, 1)
	op(&b, .HALT)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image), loc = loc) {
		return
	}
	rect_patterns(system.ram)
	put_rect(system.ram, RECT_DESC, rect)
	expected := slice.clone(system.ram)
	defer delete(expected)
	reference_rect(expected, opcode, rect)

	result, reason := run_until(&system, 4_000_000)
	testing.expect_value(t, reason, Stop_Reason.Halted, loc)
	testing.expect_value(t, result.state.native.tos, u32(0), loc)
	put_word(expected, RESULTS, 0)
	// Only the progress words may change in the descriptor.
	descriptor := system.ram[RECT_DESC:RECT_DESC + 32]
	copy(expected[RECT_DESC:RECT_DESC + 32], descriptor)
	testing.expect(t, bytes.equal(system.ram[0x4000:0x300000], expected[0x4000:0x300000]), loc = loc)
	expect_ram(t, &system, RECT_DESC + 8, {rect.dst_stride, rect.src_stride, rect.width}, loc)
	expect_ram(t, &system, RECT_DESC + 28, {rect.key}, loc)
}

@(test)
rect_copy_word_and_byte_paths :: proc(t: ^testing.T) {
	expect_rect_result(t, MOVER, {RECT_TARGET, RECT_SOURCE, 1024, 320, 320, 240, 0, 0})
	expect_rect_result(t, MOVER, {RECT_TARGET + 1, RECT_SOURCE + 3, 1024, 333, 321, 240, 0, 0})
	// A descriptor resumed mid-row continues from its next unit.
	expect_rect_result(t, MOVER, {RECT_TARGET + 40, RECT_SOURCE + 40, 512, 256, 64, 9, 40, 0})
	expect_rect_result(t, MOVER, {RECT_TARGET + 7, RECT_SOURCE + 7, 77, 77, 9, 1, 2, 0})
}

@(test)
rect_fill_word_and_byte_paths :: proc(t: ^testing.T) {
	expect_rect_result(t, FILLR, {RECT_TARGET + 3, 0x123456a7, 40, 0, 17, 5, 0, 0})
	expect_rect_result(t, FILLR, {RECT_TARGET, 0x5ac3, 256, 0, 64, 70, 0, 0})
	expect_rect_result(t, FILLR, {RECT_TARGET + 1, 0xff, 3, 0, 3, 300, 0, 0})
}

@(test)
rect_keyed_copy_skips_key_bytes :: proc(t: ^testing.T) {
	expect_rect_result(t, MOVEK, {RECT_TARGET + 1, RECT_SOURCE, 64, 37, 37, 9, 0, 0})
	// Only bits 7:0 of word 7 are the key.
	expect_rect_result(t, MOVEK, {RECT_TARGET, RECT_SOURCE + 2, 1024, 200, 130, 40, 0, 0xffffff00})
	expect_rect_result(t, MOVEK, {RECT_TARGET + 2, RECT_SOURCE + 5, 9, 9, 1, 200, 0, 0x26})
}

@(test)
rect_degenerate_returns_zero_and_writes_nothing :: proc(t: ^testing.T) {
	rects := [?]Rect{
		{RECT_TARGET, RECT_SOURCE, 0, 0, 0, 5, 0, 0},
		{RECT_TARGET, RECT_SOURCE, 0, 0, 7, 0, 0, 0},
		{0xfffffff0, 0xfffffff0, 0, 0, 0, 0xffffffff, 99, 0},
	}
	for rect in rects {
		for opcode in ([?]u32{MOVER, FILLR, MOVEK}) {
			system: Machine
			if !testing.expect(t, init(&system)) {
				return
			}
			defer destroy(&system)
			b := Builder{}
			lit(&b, RECT_DESC)
			op(&b, Opcode_Name(opcode))
			record(&b, 1)
			op(&b, .HALT)
			image := finish(&b)
			defer delete(image)
			if !testing.expect(t, load_native(&system, image)) {
				return
			}
			rect_patterns(system.ram)
			put_rect(system.ram, RECT_DESC, rect)
			before := slice.clone(system.ram)
			defer delete(before)
			result, reason := run_until(&system, 100_000)
			testing.expect_value(t, reason, Stop_Reason.Halted)
			testing.expect_value(t, result.state.native.tos, u32(0))
			put_word(before, RESULTS, 0)
			testing.expectf(t, bytes.equal(system.ram, before), "opcode %02X wrote memory", opcode)
		}
	}
}

// Each case traps with reason 15 before any transfer: the descriptor, both areas and the
// stack are left as they were.
@(private = "file")
Validation_Case :: struct {
	opcode, desc: u32,
	rect:         Rect,
}

@(private = "file")
NEAR_STACK :: u32(0x00f00000 - 16)

@(private = "file")
VALIDATION_CASES :: [?]Validation_Case{
	{MOVER, RECT_DESC, {RECT_TARGET, RECT_SOURCE, 63, 64, 64, 2, 0, 0}},
	{MOVER, RECT_DESC, {RECT_TARGET, RECT_SOURCE, 64, 63, 64, 2, 0, 0}},
	{FILLR, RECT_DESC, {RECT_TARGET, 1, 3, 0, 4, 2, 0, 0}},
	{MOVEK, RECT_DESC, {RECT_TARGET, RECT_SOURCE, 8, 7, 8, 1, 0, 0}},
	{MOVER, RECT_DESC, {RECT_TARGET, RECT_SOURCE, 64, 64, 64, 2, 64, 0}},
	{FILLR, RECT_DESC, {NEAR_STACK, 1, 16, 0, 16, 1, 0, 0}},
	{MOVER, RECT_DESC, {NEAR_STACK - 64, RECT_SOURCE, 32, 32, 16, 4, 0, 0}},
	{MOVER, RECT_DESC, {RECT_TARGET, NEAR_STACK + 8, 32, 32, 8, 1, 0, 0}},
	{MOVEK, RECT_DESC, {RECT_TARGET, NEAR_STACK, 32, 32, 16, 1, 0, 0}},
	{MOVER, RECT_DESC, {RECT_SOURCE + 0x100, RECT_SOURCE, 128, 128, 64, 8, 0, 0}},
	{MOVEK, RECT_DESC, {RECT_SOURCE, RECT_SOURCE + 0x3bf, 128, 128, 64, 8, 0, 0}},
	{MOVER, RECT_DESC, {0x00fffff0, RECT_SOURCE, 32, 32, 32, 1, 0, 0}},
	{FILLR, RECT_DESC, {0xf0060000, 1, 32, 0, 32, 1, 0, 0}},
	{FILLR, RECT_DESC, {0xf00ffff0, 1, 0x100, 0, 32, 1, 0, 0}},
	{MOVER, RECT_DESC, {RECT_TARGET, 0xf02ffff0, 32, 32, 32, 1, 0, 0}},
	{MOVER, RECT_DESC, {RECT_TARGET, RECT_SOURCE, 0x10000, 0x10000, 4, 0x10001, 0, 0}},
	{FILLR, RECT_DESC, {RECT_TARGET, 1, 0x40000000, 0, 4, 5, 0, 0}},
	{MOVER, RECT_DESC + 2, {RECT_TARGET, RECT_SOURCE, 64, 64, 64, 2, 0, 0}},
	{FILLR, 0x00ffffe4, {RECT_TARGET, 1, 64, 0, 64, 2, 0, 0}},
	{MOVEK, 0xf0100000, {RECT_TARGET, RECT_SOURCE, 64, 64, 64, 2, 0, 0}},
}

@(test)
rect_validation_traps_before_transfer :: proc(t: ^testing.T) {
	for entry, index in VALIDATION_CASES {
		testing.expectf(t, expect_rect_trap(t, entry.opcode, entry.desc, entry.rect), "case %d", index)
	}
}

// Runs the operation under a trap handler and expects reason 15 with nothing written: the
// descriptor, the code-side RAM above the trap frame and both rectangle areas are unchanged.
@(private)
expect_rect_trap :: proc(t: ^testing.T, opcode, desc: u32, rect: Rect, loc := #caller_location) -> bool {
	system: Machine
	if !testing.expect(t, init(&system), loc = loc) {
		return false
	}
	defer destroy(&system)
	b := Builder{}
	install(&b)
	lit(&b, desc)
	trap_pc := builder_pc(&b)
	op(&b, Opcode_Name(opcode))
	op(&b, .HALT)
	halting_handler(&b)
	image := finish(&b)
	defer delete(image)
	if !testing.expect(t, load_native(&system, image), loc = loc) {
		return false
	}
	rect_patterns(system.ram)
	if desc < 0x00ffffe0 {
		put_rect(system.ram, desc, rect)
	}
	areas := [2][2]u32{{0x5000, 0x80000}, {RECT_SOURCE, 0x300000}}
	before := [2][]u8{slice.clone(system.ram[0x5000:0x80000]), slice.clone(system.ram[RECT_SOURCE:0x300000])}
	defer delete(before[0])
	defer delete(before[1])
	state, _ := run_until(&system, 100_000)
	expected := initial_frame(15, trap_pc)
	expected.dsp -= 4
	expect_delivered(t, &system, state.state, expected, loc)
	expect_ram(t, &system, expected.dsp, {desc}, loc)
	unchanged := true
	for area, index in areas {
		unchanged &&= bytes.equal(before[index], system.ram[area[0]:area[1]])
	}
	return state.state.phase == .Halted && unchanged
}

// A one-row destination meeting the running opcode's slot [P, P + 1] traps, including one
// starting at P + 1. Neighbouring bytes are allowed: the copied zeros there are HALT.
@(test)
rect_destination_over_the_opcode_traps :: proc(t: ^testing.T) {
	for start in u32(0)..<5 {
		for opcode in ([?]u32{MOVER, FILLR, MOVEK}) {
			system: Machine
			if !testing.expect(t, init(&system)) {
				return
			}
			defer destroy(&system)
			b := Builder{}
			install(&b)
			lit(&b, RECT_DESC)
			trap_pc := builder_pc(&b)
			op(&b, Opcode_Name(opcode))
			op(&b, .HALT)
			halting_handler(&b)
			image := finish(&b)
			defer delete(image)
			if !testing.expect(t, load_native(&system, image)) {
				return
			}
			put_rect(system.ram, RECT_DESC, {trap_pc - 2 + start, RECT_SOURCE, 64, 64, 2, 1, 0, 0})
			state, _ := run_until(&system, 100_000)
			if start == 0 || start == 4 {
				testing.expect_value(t, state.state.phase, cpu.Phase.Halted)
				testing.expect_value(t, state.state.native.tos, u32(0))
				continue
			}
			expected := initial_frame(15, trap_pc)
			expected.dsp -= 4
			expect_delivered(t, &system, state.state, expected)
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
