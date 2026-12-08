/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native

import "core:testing"

@(test)
packed_decodes_both_slots :: proc(t: ^testing.T) {
	code := [?]byte{0x05, 0, 0xFE, 0x01, 0x78, 0x56, 0x34, 0x12, 0x32, 0xFF, 0x0E, 0xFA}
	want := [?]Instruction{
		{.ADD, 0, 2},
		{.LIT, 0x12345678, 6},
		{.LDL, 0xFFFFFC00, 2},
		{.JMP, 0x5000, 2},
	}
	step := 0
	for expected in want {
		actual, error := decode_v6(code[:], step, 0x5000)
		testing.expect_value(t, error, Validation.Valid)
		testing.expect_value(t, actual, expected)
		step += expected.size
	}
	_, odd_error := decode_v6(code[:], 1)
	testing.expect_value(t, odd_error, Validation.Image_Size)
}

@(test)
packed_encoder_boundaries :: proc(t: ^testing.T) {
	cases := [?]struct{op: Opcode, operand: u32, extension: u8}{
		{.LIT, 0xFFFFFF80, 0x80}, {.LIT, 127, 0x7F},
		{.JMP, 0x02, 0x80}, {.CALL, 0x200, 0x7F},
		{.LDL, 0xFFFFFFFC, 0}, {.STL, 0xFFFFFC00, 0xFF},
		{.ENTER, 1020, 0xFF}, {.PICK, 255, 0xFF},
		{.RDCTX, 18, 18}, {.WRCTX, 17, 17},
	}
	for item in cases {
		dst: [2]byte
		testing.expect(t, encode_v6(dst[:], item.op, item.operand, 0x100, 2))
		testing.expect_value(t, dst, [2]byte{u8(item.op), item.extension})
	}
	dst := [6]byte{1, 2, 3, 4, 5, 6}
	testing.expect(t, !encode_v6(dst[:], .JMP, 0x202, 0x100, 2))
	testing.expect(t, !encode_v6(dst[:], .CALL, 0x103, 0x100, 6))
	testing.expect(t, !encode_v6(dst[:], .WRCTX, 18, 0x100, 6))
	testing.expect_value(t, dst, [6]byte{1, 2, 3, 4, 5, 6})
}

@(test)
packed_header_is_exclusive :: proc(t: ^testing.T) {
	headers := [?]string{
		"C32N\x01\x00\x00\x00", "C32N\x02\x00\x00\x00", "C32N\x03\x00\x00\x00",
		"C32N\x04\x00\x00\x00", "C32N\x05\x00\x00\x00", "C32N\x05\x01\x00\x00",
	}
	for previous in headers {
		image := transmute([]byte)previous
		_, version := unpack(image)
		testing.expect_value(t, version, 0)
	}
	valid := [?]byte{'C', '3', '2', 'N', 6, 0, 0, 0, 0xFF, 0xFF}
	payload, version := unpack(valid[:])
	testing.expect_value(t, version, VERSION_V6)
	testing.expect_value(t, validate_v6(payload), Validation.Valid)
	testing.expect_value(t, validate_v6(payload[:0]), Validation.Image_Size)
	testing.expect_value(t, validate_v6(payload[:1]), Validation.Image_Size)
	testing.expect_value(t, validate_v6(payload, 1), Validation.Image_Size)
	valid[5] = 1
	_, version = unpack(valid[:])
	testing.expect_value(t, version, 0)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
