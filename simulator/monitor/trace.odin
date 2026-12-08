/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package monitor

import "core:fmt"
import "cons32:microcode"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// Prints one retired microword in the format-v1 trace line: the canonical source, then the
// next micro-address when it is known and not uPC + 1, the written destination and the committed flags.
trace :: proc(system: ^machine.Machine, before, after: machine.State) {
	// The instruction signal is the MIR, so the word that retired is the one held before the edge.
	word := before.instruction
	buffer: [microcode.FORMAT_BUFFER_SIZE]byte
	source := microcode.format(word, buffer[:])
	fmt.printf("clock %02d  uPC %03X  %s", after.clocks, before.micro_pc, source)
	micro, valid := microcode.decode(word)
	if !valid {
		fmt.println()
		return
	}
	if micro.seq != .HALT && after.phase != .Faulted && after.phase != .Fetch && after.micro_pc != before.micro_pc + 1 {
		fmt.printf("  -> uPC %03X", after.micro_pc)
	}
	if value, written := destination_value(system, micro, after); written {
		fmt.printf("  %s=%08X", destination_name(micro), value)
	}
	if micro.flags {
		fmt.printf("  Z=%d N=%d C=%d", after.flags & 1, (after.flags >> 1) & 1, (after.flags >> 2) & 1)
	}
	fmt.println()
}

// The value the microword wrote to its destination, read from the state after the retiring edge.
destination_value :: proc(
	system: ^machine.Machine,
	micro: microcode.Micro,
	after: machine.State,
) -> (u32, bool) {
	switch micro.dest_kind {
	case .NONE:
		return 0, false
	case .A:
		buffer: [1]u32
		words, ok := machine.read_scratch(system, .A, u32(micro.dest), 1, buffer[:])
		return words[0] if ok else 0, ok
	case .M_SPACE:
		native_state := after.native
		target := microcode.Dest_M(micro.dest)
		switch target {
		case .M0, .M1, .M2, .M3, .M4, .M5, .M6, .M7, .M8, .M9, .M10, .M11, .M12, .M13, .M14, .M15:
			return after.m[int(target)], true
		case .TOS:
			return native_state.tos, true
		case .NOS:
			return native_state.nos, true
		case .NPC:
			return native_state.npc, true
		case .DSP:
			return native_state.dsp, true
		case .RSP:
			return native_state.rsp, true
		case .RPUSH:
			return machine.peek_ram_word(system, native_state.rsp)
		case .DS_LIMIT:
			return native_state.ds_limit, true
		case .DS_BASE:
			return native_state.ds_base, true
		case .RS_LIMIT:
			return native_state.rs_limit, true
		case .RS_BASE:
			return native_state.rs_base, true
		case .IE:
			return bit_value(system, micro, after, .IE), true
		case .FAULT_VECTOR:
			return bit_value(system, micro, after, .Fault_Vector), true
		case .CTX:
			return microcode.alu_value(micro, after.a_operand, after.m_operand), true
		case .MRET_CLEAR:
			// The value is ignored, so the trace prints the ALU result.
			return microcode.alu_value(micro, after.a_operand, after.m_operand), true
		case .XCHG:
			// The value goes to TOS; the old TOS went to the named depth (ADR 0033).
			return native_state.tos, true
		case .DEEP:
			// A deep entry is not observable after the edge, so the trace prints the ALU result.
			return microcode.alu_value(micro, after.a_operand, after.m_operand), true
		}
	}
	return 0, false
}

// DEST IE and DEST FAULT_VECTOR store only bit 0, so the trace prints the full ALU result from the
// retired operands (spec/microcode/format-v1.md). A load into either prints the stored bit, since
// the loaded word is not observable.
bit_value :: proc(
	system: ^machine.Machine,
	micro: microcode.Micro,
	after: machine.State,
	bit: cpu.Signal,
) -> u32 {
	if micro.mem == .LOAD || micro.mem == .LOADB {
		return u32(cpu.cons32_cpu_observe(system.cpu_state, bit))
	}
	return microcode.alu_value(micro, after.a_operand, after.m_operand)
}

// The destination's canonical name, as the source prints it after "->".
destination_name :: proc(micro: microcode.Micro) -> string {
	if micro.dest_kind == .A {
		return fmt.tprintf("A%d", int(micro.dest))
	}
	return fmt.tprintf("%v", microcode.Dest_M(micro.dest))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
