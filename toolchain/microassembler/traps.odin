/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:fmt"

// `.traps PREFIX` makes every later `TRAP N` assemble as `JMP PREFIXN` with the same condition,
// until `.traps` with no prefix restores real TRAP words. One shared handler source can then halt
// in one image and jump to that image's trap delivery in another.
directive_traps :: proc(state: ^Assembly, tokens: []string) -> string {
	switch len(tokens) {
	case 1:
		state.trap_prefix = ""
	case 2:
		if !valid_label(tokens[1]) {
			return "Invalid .traps label prefix"
		}
		state.trap_prefix = tokens[1]
	case:
		return "Expected .traps [PREFIX]"
	}
	return ""
}

// Encodes a mapped TRAP N as a jump to the emitted microword labelled PREFIXN.
trap_jump :: proc(parse: ^Parse, reason: u64) -> string {
	label := fmt.tprintf("%s%d", parse.trap_prefix, reason)
	address, found := parse.labels[label]
	if !found || address >= parse.words {
		return fmt.tprintf("TRAP %d has no label %s", reason, label)
	}
	parse.micro.seq, parse.micro.target = .JMP, u16(address)
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
