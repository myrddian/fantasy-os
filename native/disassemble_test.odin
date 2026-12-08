/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native

import "core:fmt"
import "core:testing"

@(test)
every_stock_opcode_disassembles :: proc(t: ^testing.T) {
	for op in Opcode {
		code: [6]byte
		buffer: [96]byte
		kind := operand_kind(op)
		size := SLOT_BYTES if kind == .None else LONG_BYTES
		operand := u32(6)
		testing.expect(t, encode_v6(code[:], op, operand, 0, size))
		text, size_read := disassemble_v6(code[:size], 0, 0, buffer[:])
		want := fmt.tprintf("%v ; 00000000\n", op)
		if kind == .Context {
			want = fmt.tprintf("%v.long 6 ; 00000000\n", op)
		} else if kind != .None {
			want = fmt.tprintf("%v.long 0x00000006 ; 00000000\n", op)
		}
		testing.expect_value(t, text, want)
		testing.expect_value(t, size_read, size)
		described := describe_v6(code[:size], 0, 0)
		testing.expect(t, described.valid)
		testing.expect_value(t, described.op, op)
		testing.expect_value(t, described.size, size)
		actual, has := described.operand.?
		testing.expect_value(t, has, kind != .None)
		if has {
			testing.expect_value(t, actual, operand)
		}
	}
}

@(test)
packed_disassembly_reports_short_operands_at_their_real_addresses :: proc(t: ^testing.T) {
	code := [?]byte{0x01, 7, 0x39, 18, 0x0E, 0xFD, 0x43, 0}
	buffer: [96]byte
	text, _ := disassemble_v6(code[:], 0, 0x2000, buffer[:])
	testing.expect_value(t, text, "LIT.short 0x00000007 ; 00002000\n")
	text, _ = disassemble_v6(code[:], 2, 0x2000, buffer[:])
	testing.expect_value(t, text, "RDCTX.short 18 ; 00002002\n")
	text, _ = disassemble_v6(code[:], 4, 0x2000, buffer[:])
	testing.expect_value(t, text, "JMP.short 0x00002000 ; 00002004\n")
	text, _ = disassemble_v6(code[:], 6, 0x2000, buffer[:])
	testing.expect_value(t, text, "NOP ; 00002006\n")
}

@(test)
packed_disassembly_reports_illegal_and_truncated_encodings :: proc(t: ^testing.T) {
	code := [?]byte{0x05, 1, 0xFE, 0x43, 0xFF, 0xFF, 0xFE, 0x01, 0x34, 0x12}
	buffer: [96]byte
	for pc in 0..=6 {
		if pc % SLOT_BYTES != 0 {
			continue
		}
		text, size := disassemble_v6(code[:], pc, 0, buffer[:])
		expected := fmt.tprintf(".half 0x%04X ; %08X\n", half_at(code[:], pc), pc)
		if pc == 6 {
			expected = ".half 0x01FE ; 00000006\n.half 0x1234 ; 00000008\n"
		}
		testing.expect_value(t, text, expected)
		testing.expect_value(t, size, 4 if pc == 6 else 2)
		testing.expect(t, !describe_v6(code[:], pc, 0).valid)
	}
	tail := describe_v6(code[:], len(code), 0)
	testing.expect(t, !tail.valid)
	testing.expect_value(t, tail.size, 0)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
