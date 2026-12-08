/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

MAX_STACK_ENTRIES :: 256
MAX_FRAMES :: 64

// One native call frame: its address (FP) and the return address stored above the saved FP.
Call_Frame :: struct {
	fp:             u32,
	return_address: u32,
}

// The data stack from the top, at most max (and 256) entries. The first on-chip entries come
// from the stack buffer, where entry 0 is TOS, and the rest from RAM at DSP + 4 * index, up to
// DS_BASE. The result is allocated with context.allocator. Outside native mode it is empty.
read_data_stack :: proc(machine: ^Machine, max: int) -> []u32 {
	state := machine.cpu_state
	if cpu.cons32_cpu_observe(state, .Native_Mode) == 0 {
		return nil
	}
	dsp, base := observe(state, .DSP), observe(state, .DS_Base)
	depth := int((base - dsp) / 4) if base > dsp else 0
	count := min(depth, max, MAX_STACK_ENTRIES)
	values := make([dynamic]u32, 0, count)
	for index in 0..<count {
		value: u32
		if !cpu.cons32_cpu_stack_buffer(state, u32(index), &value) {
			word, ok := peek_ram_word(machine, dsp + 4 * u32(index))
			if !ok {
				break
			}
			value = word
		}
		append(&values, value)
	}
	return values[:]
}

// Walks the frame chain from FP (A12): the saved FP is at [FP] and the return address at
// [FP + 4] (spec/isa/native-v2.md "Calls and frames"). It stops after 64 frames, at RS_BASE, at
// a misaligned or unreadable FP, or when the saved FP does not move up the stack.
frame_chain :: proc(machine: ^Machine, max: int) -> []Call_Frame {
	state := machine.cpu_state
	frames := make([dynamic]Call_Frame, 0, min(max, MAX_FRAMES))
	if cpu.cons32_cpu_observe(state, .Native_Mode) == 0 {
		return frames[:]
	}
	base := observe(state, .RS_Base)
	fp := cpu.cons32_cpu_read_scratch(state, .A, 12)
	for len(frames) < min(max, MAX_FRAMES) && fp < base {
		saved, saved_ok := peek_ram_word(machine, fp)
		address, address_ok := peek_ram_word(machine, fp + 4)
		if !saved_ok || !address_ok {
			break
		}
		append(&frames, Call_Frame{fp, address})
		if saved <= fp {
			break
		}
		fp = saved
	}
	return frames[:]
}

// Walks the return stack from RSP up to RS_BASE for the caller chain (ADR 0034). A compiled
// function whose locals are all on the data stack has no frame, so the FP chain skips its caller,
// but every CALL still pushed its return address. Where FP names a frame, its return address is
// taken with that FP and the walk follows the saved FP. Any other word counts, with fp 0, when it
// points just after a CALL or CALLI in RAM. A frame's locals can in principle hold such a word,
// so a scanned entry is very likely, not certainly, a return address.
call_chain :: proc(machine: ^Machine, max: int) -> []Call_Frame {
	state := machine.cpu_state
	frames := make([dynamic]Call_Frame, 0, min(max, MAX_FRAMES))
	if cpu.cons32_cpu_observe(state, .Native_Mode) == 0 {
		return frames[:]
	}
	base := observe(state, .RS_Base)
	fp := cpu.cons32_cpu_read_scratch(state, .A, 12)
	for at := observe(state, .RSP); at + 4 <= base && len(frames) < min(max, MAX_FRAMES); at += 4 {
		word, ok := peek_ram_word(machine, at)
		if !ok {
			break
		}
		if at == fp && fp + 8 <= base {
			saved, _ := peek_ram_word(machine, fp)
			address, _ := peek_ram_word(machine, fp + 4)
			append(&frames, Call_Frame{fp, address})
			fp = saved if saved > fp else 0
			at += 4
		} else if after_call(machine, word) {
			append(&frames, Call_Frame{0, word})
		}
	}
	return frames[:]
}

// address follows `CALL s` or `CALLI` (2 bytes) or a long `CALL` (6) in RAM.
@(private = "file")
after_call :: proc(machine: ^Machine, address: u32) -> bool {
	CALL :: 0x10
	CALLI :: 0x2E
	LONG :: 0xFE
	if address % 2 != 0 || address < 2 || address > u32(len(machine.ram)) {
		return false
	}
	ram := machine.ram
	short := ram[address - 2]
	return short == CALL || (short == CALLI && ram[address - 1] == 0) ||
	       (address >= 6 && ram[address - 6] == LONG && ram[address - 5] == CALL)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
