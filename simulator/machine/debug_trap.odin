/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

TRAP_FRAME_WORDS :: 13

// The CPU-written prefix at offsets 0–48 and v5.1 reason-14 cause at offset 76.
TRAP_CAUSE_OFFSET :: 76
Trap_Frame :: struct {
	status, reason, pc, npc, dsp, rsp, fp:   u32,
	ds_limit, ds_base, rs_limit, rs_base:    u32,
	ie, fault_address:                       u32,
	refusal_cause:                           Maybe(u32) `json:"refusal_cause,omitempty"`,
}

// Decodes the trap frame at A18 while a trap is delivered: native mode, A18 not zero and STATUS
// at offset 0 equal to 1. It fails with no frame set, a frame the kernel has freed, and a frame
// address that is misaligned or does not fit in RAM.
read_trap_frame :: proc(machine: ^Machine) -> (frame: Trap_Frame, ok: bool) {
	state := machine.cpu_state
	address := cpu.cons32_cpu_read_scratch(state, .A, 18)
	if cpu.cons32_cpu_observe(state, .Native_Mode) == 0 || address == 0 {
		return {}, false
	}
	words: [TRAP_FRAME_WORDS]u32
	for index in 0..<TRAP_FRAME_WORDS {
		words[index], ok = peek_ram_word(machine, address + 4 * u32(index))
		if !ok || index == 0 && words[0] != 1 {
			return {}, false
		}
	}
	cause: Maybe(u32)
	if words[1] == 14 && cpu.cons32_cpu_observe(state, .Bus_Profile) == cpu.BUS_PROFILE_V5_1 {
		value, present := peek_ram_word(machine, address + TRAP_CAUSE_OFFSET)
		if !present {
			return {}, false
		}
		cause = value
	}
	return {
		words[0], words[1], words[2], words[3], words[4], words[5], words[6],
		words[7], words[8], words[9], words[10], words[11], words[12], cause,
	}, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
