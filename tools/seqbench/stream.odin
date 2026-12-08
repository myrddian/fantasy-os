/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package seqbench

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import "core:strconv"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

STREAM_BYTES :: 32768
STREAM_WORDS :: STREAM_BYTES / 4
SECTOR_WORDS :: 128
DISK_BUFFER :: 0xf0054000
KERNEL_CURRENT_TASK :: machine.KERNEL_INFO_ADDRESS + 8 * 4

Stream_Mode :: enum {Full, Serial, Pipeline}
Stream_Field :: enum int {
	Phase, Elapsed, Chunk, Consumer, Producer, Read_In_Flight, Computing,
	Words_Done, Hash, Read_Count, First_Ready, Max_Read, Wait_Edges, Wait_Yields,
	Buffer_0, Buffer_1, Buffer_Bytes,
}

stream_word :: proc(system: ^machine.Machine, field: Stream_Field) -> u32 {
	return result_word(system, int(field))
}

stream_expected :: proc(index: u32) -> u32 {
	return (index * 0x49cf13) ~ ((index >> 4) * 0x85e99b) ~ 0x32664a32
}

Stream_Trace :: struct {
	mode: Stream_Mode,
	chunk, consumer, base0, base1: u32,
	physical_reads, copied_words, done, sectors: u32,
	lbas: [STREAM_WORDS / SECTOR_WORDS]u32,
	lba_hash, controller_lba_hash: u32,
	retired, consuming_retired, grants_during_compute, concurrent_retirements: u64,
	words_during_read, words_during_copy, disk_status: u32,
	requested_phase, run_phase: u32,
	started: bool,
}

when cpu.ABI_VERSION >= 19 {
	exact_destination :: proc(stats: ^Stream_Trace) -> u32 {
		offset := stats.copied_words * 4
		if stats.mode == .Full {
			return stats.base0 + offset
		}
		if stats.mode == .Pipeline && (offset / stats.chunk) % 2 != 0 {
			return stats.base1 + offset % stats.chunk
		}
		return stats.base0 + offset % stats.chunk
	}

	observe_sector :: proc(system: ^machine.Machine, stats: ^Stream_Trace) {
		status := machine.read_register(system, machine.DISK_STATUS_INDEX)
		if stats.disk_status == 1 && status == 2 {
			stats.sectors += 1
			lba := machine.read_register(system, machine.DISK_LBA_INDEX)
			stats.controller_lba_hash = (stats.controller_lba_hash ~ lba) * 16777619
		}
		stats.disk_status = status
	}

	record_completed_copy :: proc(system: ^machine.Machine, stats: ^Stream_Trace, channel: u32) -> bool {
		channels, valid := machine.inspect_sequencer(system)
		job := channels[channel]
		lba := machine.read_register(system, machine.DISK_LBA_INDEX)
		if !valid || job.system_kind != 1 || job.state != u32(machine.Sequencer_State.Done) ||
		   job.progress != SECTOR_WORDS || stats.done >= len(stats.lbas) || lba == 0 {
			return false
		}
		for old in stats.lbas[:stats.done] {
			if old == lba {
				return false
			}
		}
		stats.lbas[stats.done] = lba
		stats.lba_hash = (stats.lba_hash ~ lba) * 16777619
		stats.done += 1
		return true
	}

	record_copy_beat :: proc(system: ^machine.Machine, stats: ^Stream_Trace, bus: cpu.Machine_Bus_Report) -> bool {
		if bus.command == .Read && bus.address >= DISK_BUFFER && bus.address < DISK_BUFFER + 512 {
			if stats.physical_reads != stats.copied_words || stats.physical_reads >= STREAM_WORDS ||
			   bus.address != DISK_BUFFER + 4 * (stats.physical_reads % SECTOR_WORDS) ||
			   bus.reply_low != stream_expected(stats.physical_reads) {
				return false
			}
			stats.physical_reads += 1
		} else if bus.command == .Write && bus.address < system.ram_bytes {
			if stats.physical_reads != stats.copied_words + 1 || bus.address != exact_destination(stats) ||
			   bus.data != stream_expected(stats.copied_words) {
				return false
			}
			stats.copied_words += 1
			if stats.copied_words % SECTOR_WORDS == 0 {
				return record_completed_copy(system, stats, bus.source - 2)
			}
		} else {
			return false
		}
		return true
	}

	active_disk_copy :: proc(system: ^machine.Machine) -> bool {
		channels, valid := machine.inspect_sequencer(system)
		if valid {
			for job in channels {
				if job.system_kind == 1 && job.state > 0 && job.state < u32(machine.Sequencer_State.Done) {
					return true
				}
			}
		}
		return false
	}

	stream_edge :: proc(system: ^machine.Machine, stats: ^Stream_Trace) -> bool {
		measuring := stream_word(system, .Phase) == RUNNING
		if measuring && !stats.started {
			stats.run_phase = timer_phase(system)
			stats.started = true
		}
		before := stream_word(system, .Words_Done)
		read_pending := stream_word(system, .Read_In_Flight) != 0
		task, _ := endian.get_u32(system.ram[KERNEL_CURRENT_TASK:][:4], .Little)
		computing := task == stats.consumer && stream_word(system, .Computing) != 0

		bus: cpu.Machine_Bus_Report
		event := cpu.cons32_machine_step(system.cpu_state, &system.ram[0], &system.rom[0],
		                                 system.ram_bytes, &system.devices[0], &bus)
		if event == .Idle || event == .Trapped {
			return false
		}
		if !measuring {
			return true
		}
		stats.retired += u64(event == .Retired)
		stats.consuming_retired += u64(computing && event == .Retired)
		observe_sector(system, stats)
		if bus.source >= 2 && (bus.reply_high & 7) != 0 {
			if (bus.reply_high & 7) != 1 || !record_copy_beat(system, stats, bus) {
				fmt.eprintln("Unexpected physical storage transaction")
				return false
			}
			stats.grants_during_compute += u64(computing)
			stats.concurrent_retirements += u64(computing && event == .Retired)
		}
		completed := stream_word(system, .Words_Done) - before
		if completed != 0 {
			if !computing || completed != 16 {
				return false
			}
			if read_pending {
				stats.words_during_read += completed
			}
			if active_disk_copy(system) {
				stats.words_during_copy += completed
			}
		}
		return true
	}

	stream_metrics :: proc(system: ^machine.Machine, stats: ^Stream_Trace, trial: bool) -> bool {
		if !machine.send_mail(system, 1) {
			return false
		}
		for _ in 0 ..< RUN_LIMIT {
			if stream_word(system, .Phase) == DONE {
				hash := u32(2166136261)
				for i in 0 ..< STREAM_WORDS {
					hash = (hash ~ stream_expected(u32(i))) * 16777619
				}
				copies := u32(STREAM_WORDS / SECTOR_WORDS) if trial else 0
				reads := u32(1) if stats.mode == .Full else STREAM_BYTES / stats.chunk
				return stream_word(system, .Hash) == hash && stream_word(system, .Words_Done) == STREAM_WORDS &&
				       stream_word(system, .Read_Count) == reads && stats.done == copies &&
				       stats.copied_words == copies * SECTOR_WORDS && stats.physical_reads == stats.copied_words &&
				       stats.sectors >= STREAM_WORDS / SECTOR_WORDS
			}
			if stream_word(system, .Phase) == FAILED || !stream_edge(system, stats) {
				break
			}
		}
		return false
	}

	timer_phase :: proc(system: ^machine.Machine) -> u32 {
		return machine.read_register(system, 0) - machine.read_register(system, 1)
	}

	align_stream :: proc(system: ^machine.Machine, phase: u32) -> bool {
		period := machine.read_register(system, 0)
		current := timer_phase(system)
		if phase >= period || current > period {
			return false
		}
		delay := (period + phase - current) % period
		return delay == 0 || advance(system, delay)
	}
}

stream_main :: proc() -> bool {
	when cpu.ABI_VERSION >= 19 {
		if len(os.args) != 8 {
			return false
		}
		mode: Stream_Mode
		switch os.args[4] {
		case "full":     mode = .Full
		case "serial":   mode = .Serial
		case "pipeline": mode = .Pipeline
		case: return false
		}
		system: machine.Machine
		if !machine.init(&system) {
			return false
		}
		defer machine.destroy(&system)
		cmd := fmt.tprintf("run seqstrm %s %s\n", os.args[4], os.args[5])
		if !setup_file(&system, os.args[2], os.args[3], cmd) {
			fmt.eprintln("Stream fixture did not reach READY")
			return false
		}
		phase, parsed := strconv.parse_uint(os.args[7])
		if !parsed || phase >= 160000 || !align_stream(&system, u32(phase)) {
			fmt.eprintln("Could not align launch to the scheduler timer")
			return false
		}
		stats := Stream_Trace{
			mode = mode, chunk = stream_word(&system, .Chunk), consumer = stream_word(&system, .Consumer),
			base0 = stream_word(&system, .Buffer_0), base1 = stream_word(&system, .Buffer_1),
			lba_hash = 2166136261, controller_lba_hash = 2166136261,
			disk_status = machine.read_register(&system, machine.DISK_STATUS_INDEX),
			requested_phase = u32(phase),
		}
		if stats.chunk == 0 || !stream_metrics(&system, &stats, os.args[6] == "trial") {
			fmt.eprintfln("Stream stopped in phase %d after %d input words, %d reads, hash %08x",
			              stream_word(&system, .Phase), stream_word(&system, .Words_Done),
			              stream_word(&system, .Read_Count), stream_word(&system, .Hash))
			fmt.eprintfln("Physical storage counts: %d controller completions, %d list reads, %d list writes",
			              stats.sectors, stats.physical_reads, stats.copied_words)
			return false
		}
		print_stream(&system, &stats, os.args[6], os.args[4])
		return true
	} else {
		return false
	}
}

print_stream :: proc(system: ^machine.Machine, stats: ^Stream_Trace, policy, mode: string) {
	fmt.printfln("%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%08x\t%d\t%d\t%d\t%08x\t%d\t%d\t%08x\t%d\t%d\t%d\t%d",
	             policy, mode, stats.chunk, stats.requested_phase, stats.run_phase,
	             stream_word(system, .Buffer_Bytes), stream_word(system, .Read_Count),
	             stream_word(system, .Elapsed), stream_word(system, .First_Ready), stream_word(system, .Max_Read),
	             stream_word(system, .Wait_Edges), stream_word(system, .Wait_Yields), stream_word(system, .Hash),
	             stats.retired, stats.consuming_retired, stats.sectors, stats.controller_lba_hash,
	             stats.done, stats.copied_words,
	             stats.lba_hash, stats.words_during_read, stats.words_during_copy,
	             stats.grants_during_compute, stats.concurrent_retirements)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
