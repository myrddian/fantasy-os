/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"

// Flagged refusals inside a rectangle (spec/isa/native-v6.md "Faults and refusals"): the result
// is the exact count of units outstanding, the refused unit included, and the descriptor keeps
// the start of the chunk that refused. Font RAM ends at FONT_END, where IRQ PENDING refuses
// stores; IRQ_ACK refuses loads.
@(private = "file")
FONT_END :: u32(0xf005a000)

@(private = "file")
Rect_Refusal :: struct {
	opcode:  u32,
	rect:    Rect,
	result:  u32,
	// Words 0, 1, 5 and 6 of the descriptor afterwards, the start of the refusing chunk.
	resumed: [4]u32,
}

@(private = "file")
REFUSAL_CASES :: [?]Rect_Refusal{
	// One row, refused in its middle: 3 of 6 bytes are stored.
	{FILLR, {FONT_END - 3, 0x5a, 16, 0, 6, 1, 0, 0}, 3, {FONT_END - 3, 0x5a, 1, 0}},
	// Refused in the middle of the second row, within the quarter first chunk of 8 bytes.
	{FILLR, {FONT_END - 18, 0x5a, 16, 0, 3, 2, 0, 0}, 1, {FONT_END - 18, 0x5a, 2, 0}},
	// The first chunk ends 3 bytes into row 1, so the refusing chunk starts there.
	{FILLR, {FONT_END - 19, 0x5a, 16, 0, 5, 2, 0, 0}, 2, {FONT_END, 0x5a, 1, 3}},
	// The first chunk takes row 0, and the second refuses 5 bytes into row 3: 29 of 32 stored.
	{FILLR, {FONT_END - 53, 0x5a, 16, 0, 8, 4, 0, 0}, 3, {FONT_END - 37, 0x5a, 3, 0}},
	{MOVER, {FONT_END - 53, RECT_SOURCE + 1, 16, 8, 8, 4, 0, 0}, 3,
	 {FONT_END - 37, RECT_SOURCE + 9, 3, 0}},
	// Words: row 1's second word is refused, the last of 4.
	{MOVER, {FONT_END - 12, RECT_SOURCE, 8, 8, 8, 2, 0, 0}, 1, {FONT_END - 12, RECT_SOURCE, 2, 0}},
	// A MOVEK whose source load is refused (rect_refused_load): 2 of 4 bytes are copied.
	{MOVEK, {RECT_TARGET, IRQ_ACK - 2, 64, 64, 4, 1, 0, 0xff}, 2, {RECT_TARGET, IRQ_ACK - 2, 1, 0}},
	// A MOVEK refused in the middle of its second row, within its 16-byte first chunk.
	{MOVEK, {FONT_END - 21, RECT_SOURCE + 1, 16, 8, 8, 2, 0, 0xff}, 3,
	 {FONT_END - 21, RECT_SOURCE + 1, 2, 0}},
}

@(test)
rect_flagged_refusal_returns_the_units_outstanding :: proc(t: ^testing.T) {
	for entry, index in REFUSAL_CASES {
		system: Machine
		if !testing.expect(t, init(&system)) {
			return
		}
		defer destroy(&system)
		b := Builder{}
		lit(&b, 0)
		with(&b, .WRCTX, 14)
		lit(&b, RECT_DESC)
		op(&b, Opcode_Name(entry.opcode))
		op(&b, .HALT)
		image := finish(&b)
		defer delete(image)
		if !testing.expect(t, load_native(&system, image)) {
			return
		}
		rect_patterns(system.ram)
		put_rect(system.ram, RECT_DESC, entry.rect)
		result, reason := run_until(&system, 100_000)
		state := result.state.native
		testing.expectf(t, reason == .Halted && state.tos == entry.result, "case %d: %v result %d",
		                index, reason, state.tos)
		testing.expectf(t, state.dsp == 0x00f00000 - 4 && state.fault_count == 1,
		                "case %d: dsp %08X, %d refusals", index, state.dsp, state.fault_count)
		rect := entry.rect
		resumed := entry.resumed
		expect_ram(t, &system, RECT_DESC, {resumed[0], resumed[1], rect.dst_stride, rect.src_stride,
		           rect.width, resumed[2], resumed[3], rect.key})
		if entry.opcode == MOVEK && rect.src == IRQ_ACK - 2 {
			// IRQ ENABLE reads 0, so its two upper bytes are copied and nothing after them.
			want := [4]u8{0, 0, u8(13 * 2 + 101), u8(13 * 3 + 101)}
			for lane in u32(0)..<4 {
				testing.expectf(t, system.ram[RECT_TARGET + lane] == want[lane], "case %d: byte %d",
				                index, lane)
			}
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
