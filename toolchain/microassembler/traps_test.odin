/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:testing"

// `.traps PREFIX` turns every later TRAP N into a jump to PREFIXN with the same condition and
// datapath, and `.traps` alone restores real TRAP words.
@(test)
traps_map_to_labels :: proc(t: ^testing.T) {
	source := ".traps t_\n    IF Z TRAP 9\n    ADD A1 ONE -> A1 IF NZ TRAP 0x6\n    TRAP 1\n.traps\n" +
		"    TRAP 9\nt_9: HALT\nt_6: HALT\nt_1: HALT\n"
	program, diagnostic := assemble(source)
	testing.expect_value(t, diagnostic.message, "")
	expected, _ := assemble("IF Z JMP 4\nADD A1 ONE -> A1 IF NZ JMP 5\nJMP 6\nTRAP 9\nHALT\nHALT\nHALT")
	testing.expect(t, program == expected)

	// Without the directive TRAP is unchanged, and a label named like a stub is ordinary.
	plain, _ := assemble("TRAP 9\nt_9: HALT\n")
	trap, _ := assemble("TRAP 9\nHALT\n")
	testing.expect(t, plain == trap)
}

@(test)
traps_rejections :: proc(t: ^testing.T) {
	cases := [?]struct {
		source:  string,
		line:    int,
		message: string,
	} {
		{".traps a b\nHALT\n", 1, "Expected .traps [PREFIX]"},
		{".traps 9x\nHALT\n", 1, "Invalid .traps label prefix"},
		{"t_3: HALT\n.traps t_\nHALT\nIF C TRAP 4\n", 4, "TRAP 4 has no label t_4"},
		{".traps t_\nTRAP 2\nt_2:\n", 2, "TRAP 2 has no label t_2"},
	}
	for entry in cases {
		_, diagnostic := assemble(entry.source)
		testing.expectf(t, diagnostic.line == entry.line && diagnostic.message == entry.message,
		                "%q: line %d: %s", entry.source, diagnostic.line, diagnostic.message)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
