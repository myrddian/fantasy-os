/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package trackerbench

import "core:encoding/endian"
import "core:fmt"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

SEQ_BASE :: 0xf005e100
SEQ_WINDOW :: 0x80
SAMPLE_MASK :: 0xff0000

Live_Program :: struct {
	base, pairs, generation:   u32,
	pc, deadline, count, done: u32,
}

Live_Trace :: struct {
	programs: [4]Live_Program,
	commits:  strings.Builder,
	jobs, batches, stores, faults, first_start: u32,
}

seq_peek :: proc(system: ^machine.Machine, channel, offset: u32) -> u32 {
	value: u32
	address := SEQ_BASE + channel * SEQ_WINDOW + offset
	cpu.cons32_machine_seq_peek(system.cpu_state, &system.devices[0], address, &value)
	return value
}

list_word :: proc(system: ^machine.Machine, base, word: u32) -> u32 {
	index := int(base) + int(word) * 4
	value, _ := endian.get_u32(system.ram[index:][:4], .Little)
	return value
}

next_batch :: proc(system: ^machine.Machine, program: ^Live_Program) -> bool {
	pc := program.pc
	if pc >= program.pairs {
		return false
	}
	first := list_word(system, program.base, 2 * pc)
	second := list_word(system, program.base, 2 * pc + 1)
	if first == 0 && second == 0 {
		program.deadline = 0
		return pc + 1 == program.pairs
	}
	if first != 0x20000005 || second == 0 || pc + 1 >= program.pairs {
		return false
	}
	batch := list_word(system, program.base, 2 * (pc + 1))
	count := batch & 255
	if batch != 0x90000000 | count || count > 128 ||
	   list_word(system, program.base, 2 * (pc + 1) + 1) != 0 ||
	   pc + 2 + (count + 1) / 2 >= program.pairs {
		return false
	}
	program.deadline = second
	program.count = count
	return true
}

observe_start :: proc(system: ^machine.Machine, live: ^Live_Trace, channel, clock: u32) -> bool {
	if seq_peek(system, channel, 0x18) & SAMPLE_MASK == 0 || live.programs[channel].deadline != 0 {
		return false
	}
	program := Live_Program{
		base       = seq_peek(system, channel, 0x00),
		pairs      = seq_peek(system, channel, 0x04),
		generation = seq_peek(system, channel, 0x2c),
	}
	if program.generation == 0 || program.pairs > 4096 || program.base > system.ram_bytes ||
	   program.pairs * 8 > system.ram_bytes - program.base || !next_batch(system, &program) {
		return false
	}
	live.programs[channel] = program
	if live.jobs == 0 {
		live.first_start = clock
	}
	live.jobs += 1
	return program.deadline > clock
}

write_batch :: proc(system: ^machine.Machine, live: ^Live_Trace, program: Live_Program, channel, edge: u32) {
	fmt.sbprintf(&live.commits, "%d\t%d\t%d\t%d\t%d\t%d\t",
	             edge, channel, program.generation, program.done + 1, program.pc, program.count)
	for i in 0 ..< program.count {
		if i != 0 {
			strings.write_byte(&live.commits, ',')
		}
		value := list_word(system, program.base, 2 * (program.pc + 2) + i)
		fmt.sbprintf(&live.commits, "%08x", value)
	}
	strings.write_byte(&live.commits, '\n')
	live.batches += 1
	live.stores += program.count
}

observe_live :: proc(system: ^machine.Machine, live: ^Live_Trace, bus: cpu.Machine_Bus_Report, clock: u32) -> bool {
	flags := u64(bus.reply_high) << 32
	if bus.command == .Write && bus.source == 1 && flags & cpu.BUS_READY != 0 &&
	   flags & (cpu.BUS_ERROR | cpu.BUS_REFUSED) == 0 && bus.address >= SEQ_BASE + 0x24 &&
	   bus.address < SEQ_BASE + 4 * SEQ_WINDOW && (bus.address - SEQ_BASE) % SEQ_WINDOW == 0x24 {
		channel := (bus.address - SEQ_BASE) / SEQ_WINDOW
		if bus.data == 1 && !observe_start(system, live, channel, clock) {
			return false
		}
		if bus.data == 2 && live.programs[channel].deadline != 0 {
			if seq_peek(system, channel, 0x3c) != live.programs[channel].done {
				return false
			}
			live.programs[channel].deadline = 0
		}
	}
	for &program, index in live.programs {
		if program.deadline == 0 || clock + 1 < program.deadline {
			continue
		}
		channel := u32(index)
		progress := seq_peek(system, channel, 0x3c)
		if clock + 1 == program.deadline {
			if progress != program.done {
				return false
			}
			continue
		}
		next_pc := program.pc + 2 + (program.count + 1) / 2
		if progress == program.done + 1 && seq_peek(system, channel, 0x38) == next_pc {
			write_batch(system, live, program, channel, clock)
			program.pc = next_pc
			program.done += 1
			if clock != program.deadline || !next_batch(system, &program) {
				return false
			}
		} else if progress == program.done && seq_peek(system, channel, 0x28) & 255 == 11 {
			program.deadline = 0
			live.faults += 1
		} else {
			return false
		}
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
