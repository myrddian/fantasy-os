/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import "cons32:native"

// The stack exchanges of ADR 0033 (spec/isa/native-v6.md#stack-exchange): PICK n, XCH n and
// PUT n, with n counted from TOS = 0. Depths up to 62 run on the buffer, deeper ones on RAM.
// Expected stacks come from a list model of the semantics, not from the machine.

@(private = "file")
Exchange_Case :: struct {
	op:      native.Opcode,
	depth:   u32,
	pushed:  int, // values 1000, 1001, ... pushed, the last on top
	dropped: int, // then dropped from the top, so deeper entries can be spilled to RAM
	short:   bool,
}

// The model: index 0 is TOS.
@(private = "file")
model :: proc(c: Exchange_Case) -> [dynamic]u32 {
	stack: [dynamic]u32
	for index := c.pushed - c.dropped - 1; index >= 0; index -= 1 {
		append(&stack, 1000 + u32(index))
	}
	n := int(c.depth)
	#partial switch c.op {
	case .PICK:
		inject_at(&stack, 0, stack[n])
	case .XCH:
		stack[0], stack[n] = stack[n], stack[0]
	case .PUT:
		stack[n] = stack[0]
		ordered_remove(&stack, 0)
	}
	return stack
}

@(private = "file")
operation :: proc(b: ^Builder, c: Exchange_Case) {
	if c.short {
		raw_slots(b, u16(c.op) | u16(c.depth) << 8)
	} else {
		with(b, c.op, c.depth)
	}
}

@(private = "file")
expect_exchange :: proc(t: ^testing.T, c: Exchange_Case, loc := #caller_location) {
	system: Machine
	if !testing.expect(t, init(&system), loc = loc) {
		return
	}
	defer destroy(&system)

	expected := model(c)
	defer delete(expected)
	b: Builder
	for index in 0 ..< c.pushed {
		lit(&b, 1000 + u32(index))
	}
	for _ in 0 ..< c.dropped {
		op(&b, .DROP)
	}
	operation(&b, c)
	record(&b, len(expected))
	op(&b, .HALT)
	run_v2(t, &system, &b, loc)
	expect_ram(t, &system, RESULTS, expected[:], loc)
}

// Each op at depth 1, 15, the near limit 62 and beyond it, with the entry on chip and spilled.
// 70 pushes leave 64 entries on chip and 1000-1005 in RAM; dropping 60 then leaves only the
// top 4 on chip. Depth 63 is on chip at 64 entries but takes the far path through RAM.
@(test)
exchange_semantics :: proc(t: ^testing.T) {
	layouts := [?]struct {
		depth:           u32,
		pushed, dropped: int,
	} {
		{0, 3, 0},
		{1, 3, 0},
		{2, 3, 0}, // n = depth - 1, the deepest valid entry
		{9, 70, 60},
		{62, 63, 0},
		{15, 20, 0},
		{7, 70, 60},
		{62, 64, 0},
		{62, 70, 0},
		{62, 130, 60},
		{63, 70, 0},
		{69, 70, 0},
		{70, 140, 60},
		{200, 210, 0},
	}
	for op in ([?]native.Opcode{.PICK, .XCH, .PUT}) {
		for layout in layouts {
			for short in ([?]bool{false, true}) {
				c := Exchange_Case{op, layout.depth, layout.pushed, layout.dropped, short}
				expect_exchange(t, c)
			}
		}
	}
}

// SWAP is XCH 1 in one microword and keeps its results, on chip and from RAM.
@(test)
exchange_swap :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 1)
	lit(&b, 2)
	op(&b, .SWAP)
	record(&b, 2, 0)
	for value in 0 ..< u32(66) {
		lit(&b, value)
	}
	for _ in 0 ..< 64 {
		op(&b, .DROP)
	}
	op(&b, .SWAP) // both entries come back from RAM
	record(&b, 2, 2)
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, {1, 2, 0, 1})
}

// A depth at or beyond the stack's depth is reason 1 before any change, near or far. PICK on
// a full stack is reason 2.
@(test)
exchange_traps :: proc(t: ^testing.T) {
	for op in ([?]native.Opcode{.PICK, .XCH, .PUT}) {
		for n in ([?]u32{2, 62, 63, 0x40000000, 0xFFFFFFFF}) {
			b: Builder
			lit(&b, 5)
			lit(&b, 6)
			with(&b, op, n)
			state := expect_native_fault(t, &b, .Micro_Trap, 1)
			testing.expect_value(t, state.native.dsp, 0x00EFFFF8)
			testing.expect_value(t, state.native.tos, 6)
			testing.expect_value(t, state.native.nos, 5)
		}
		empty: Builder
		with(&empty, op, 0)
		expect_native_fault(t, &empty, .Micro_Trap, 1)
	}
	full: Builder
	lit(&full, 1)
	with(&full, .RDCTX, 0)
	with(&full, .WRCTX, 2) // DS_LIMIT = DSP
	with(&full, .PICK, 0)
	expect_native_fault(t, &full, .Micro_Trap, 2)
}

@(private = "file")
store_word :: proc(b: ^Builder, value, address: u32) {
	lit(b, value)
	lit(b, address)
	op(b, .STORE)
}

@(private = "file")
short_op :: proc(b: ^Builder, opcode: native.Opcode, depth: u16) {
	raw_slots(b, u16(opcode) | depth << 8)
}

// Exchanges whose net effect leaves the top 12 entries as they were.
@(private = "file")
identity_exchanges :: proc(b: ^Builder) {
	short_op(b, .XCH, 9)
	short_op(b, .XCH, 9)
	short_op(b, .PICK, 4)
	short_op(b, .PUT, 0)
	short_op(b, .PICK, 3)
	short_op(b, .PUT, 4)
	for _ in 0 ..< 3 {
		short_op(b, .XCH, 1) // three 3-cycles of the top three entries
		short_op(b, .XCH, 2)
	}
	short_op(b, .PICK, 11)
	short_op(b, .XCH, 11)
	short_op(b, .PUT, 11)
}

// Pushes and drops 70 entries, which spills the interrupted task's entries to RAM, counts and
// acknowledges timer 0.
@(private = "file")
spilling_handler :: proc(b: ^Builder) {
	mark(b, "handler")
	for _ in 0 ..< 70 {
		short_op(b, .LIT, 0)
	}
	for _ in 0 ..< 70 {
		op(b, .DROP)
	}
	lit(b, COUNTER)
	op(b, .LOAD)
	lit(b, 1)
	op(b, .ADD)
	lit(b, COUNTER)
	op(b, .STORE)
	store_word(b, 1, IRQ_ACK)
	op(b, .IRET)
}

// Interrupts land between exchanges, and the handler's spill makes the next exchange refill.
// The loop ends after N interrupts and must leave the stack as it found it.
@(test)
exchange_interrupted :: proc(t: ^testing.T) {
	PERIOD :: 701
	N :: 6
	ENTRIES :: 12
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	branch(&b, .LIT, "handler")
	op(&b, .SETIVEC)
	for index in 0 ..< u32(ENTRIES) {
		lit(&b, 1000 + index)
	}
	store_word(&b, PERIOD, TIMER0_PERIOD)
	store_word(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	mark(&b, "loop")
	identity_exchanges(&b)
	lit(&b, COUNTER)
	op(&b, .LOAD)
	lit(&b, N)
	op(&b, .EQ)
	branch(&b, .JZ, "loop")
	op(&b, .DI)
	store_word(&b, 0, TIMER0_PERIOD)
	record(&b, ENTRIES)
	op(&b, .HALT)
	spilling_handler(&b)

	run_v2(t, &system, &b)
	expect_ram(t, &system, COUNTER, {N})
	expected: [ENTRIES]u32
	for index in 0 ..< ENTRIES {
		expected[index] = 1000 + u32(ENTRIES - 1 - index)
	}
	expect_ram(t, &system, RESULTS, expected[:])
}


// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
