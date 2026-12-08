/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "cons32:microcode"

// The boot program, whose reference behavior is described in README.md and checked by
// tests/integration/monitor.sh: a field round trip that
// leaves A2 = 3 and M1 = 0x21 on success (A2 = 1 on failure).
@(private)
boot_program :: proc() -> microcode.Program {
	program := microcode.empty_program()
	words := [?]microcode.Micro{
		{alu = .ADD, a = 0, m = .ONE, dest_kind = .A, dest = 0},                   // ADD A0 ONE -> A0
		{alu = .ADD, a = 0, m = .ONE, dest_kind = .M_SPACE, dest = u8(microcode.Dest_M.M0)},
		{alu = .DEPOSIT, a = 0, m = .M0, dest_kind = .M_SPACE, dest = u8(microcode.Dest_M.M1),
		 position = 4, width = 3},                                                // M1 = 0x21
		{alu = .EXTRACT, a = 0, m = .M1, dest_kind = .A, dest = 1, position = 4, width = 3},
		{alu = .SUB, a = 1, m = .M0, flags = true},                               // Compare A1 with M0
		{seq = .JMP, cond = .Z, target = 8},                                      // Success on equality
		{alu = .PASS_M, a = 0, m = .ONE, dest_kind = .A, dest = 2},               // Failure marker
		{seq = .HALT},
		{alu = .ADD, a = 1, m = .ONE, dest_kind = .A, dest = 2},                  // A2 = 3
		{seq = .HALT},
	}
	for word, index in words {
		program.control[index] = microcode.HALT_WORD if word.seq == .HALT else microcode.encode(word)
	}
	return program
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
