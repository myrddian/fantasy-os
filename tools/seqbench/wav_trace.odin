/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package seqbench

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

Wav_Trace :: struct {
	retired: u64,
	disk_reads, disk_writes, disk_done, disk_live, pcm_live, disk_word: u32,
	data_start, controller_payload, controller_live: u32,
}

when cpu.ABI_VERSION >= 19 {
	wav_access :: proc(system: ^machine.Machine, stats: ^Wav_Trace,
	                   bus: cpu.Machine_Bus_Report, pcm_channel: u32, playing: bool) -> bool {
		if bus.reply_high & 7 != 1 {
			return false
		}
		if bus.source == pcm_channel {
			stats.pcm_live += u32(playing && bus.command == .Read)
			return bus.command == .Read
		}
		if bus.command == .Read && bus.address >= 0xf0054000 && bus.address < 0xf0054200 {
			if stats.disk_reads != stats.disk_writes ||
			   bus.address != 0xf0054000 + 4 * (stats.disk_reads % 128) {
				return false
			}
			stats.disk_word = bus.reply_low
			stats.disk_reads += 1
			return true
		}
		if bus.command != .Write || bus.address >= system.ram_bytes ||
		   stats.disk_reads != stats.disk_writes + 1 || bus.data != stats.disk_word {
			return false
		}
		stats.disk_writes += 1
		if stats.disk_writes % 128 == 0 {
			channels, valid := machine.inspect_sequencer(system)
			job := channels[bus.source - 2]
			if !valid || job.system_kind != 1 || job.state != u32(machine.Sequencer_State.Done) ||
			   job.progress != 128 {
				return false
			}
			stats.disk_done += 1
			stats.disk_live += u32(playing)
		}
		return true
	}

	wav_read_window :: proc(system: ^machine.Machine, trace: ^Wav_Trace, playing: bool) -> bool {
		pcm_channel := wav_word(system, .Pcm_Channel) + 2
		status := machine.read_register(system, machine.DISK_STATUS_INDEX)
		for _ in 0 ..< WAV_BUDGET {
			bus: cpu.Machine_Bus_Report
			event := cpu.cons32_machine_step(system.cpu_state, &system.ram[0], &system.rom[0],
			                                 system.ram_bytes, &system.devices[0], &bus)
			if event == .Idle || event == .Trapped {
				return false
			}
			trace.retired += u64(event == .Retired)
			next := machine.read_register(system, machine.DISK_STATUS_INDEX)
			if status == 1 && next == 2 &&
			   machine.read_register(system, machine.DISK_LBA_INDEX) >= trace.data_start {
				trace.controller_payload += 1
				trace.controller_live += u32(playing)
			}
			status = next
			if bus.source >= 2 && (bus.reply_high & 7) != 0 &&
			   !wav_access(system, trace, bus, pcm_channel, playing) {
				fmt.eprintfln("Unexpected reply in WAV disk window: %v", bus)
				return false
			}
			// Switch back to batching after the last observed edge of this call.
			if wav_word(system, .Read_Active) == 0 {
				break
			}
		}
		return true
	}

	wav_failure_state :: proc(system: ^machine.Machine) {
		count := wav_word(system, .Trace_Count)
		fmt.eprintfln("PCM underruns %d, guest phase %d, published tail %d, read in flight %d, logged chunks %d",
		              wav_peek(system, 0xf005e014), wav_word(system, .Phase), wav_word(system, .Published_Words),
		              wav_word(system, .Read_Active), count)
		base := wav_word(system, .Trace_Base)
		if count == 0 || count > 300 || u64(base) + u64(count) * WAV_REFILL_BYTES > u64(system.ram_bytes) {
			return
		}
		last := base + (count - 1) * WAV_REFILL_BYTES
		offset, _ := endian.get_u32(system.ram[last:], .Little)
		read, _ := endian.get_u32(system.ram[last + 8:], .Little)
		service, _ := endian.get_u32(system.ram[last + 12:], .Little)
		fmt.eprintfln("Last completed chunk at %d payload bytes: read %d edges, service %d", offset, read, service)
		fmt.eprintfln("CPU load jobs %d, deadline misses %d, max turnaround %d edges, hash %08x",
		              wav_word(system, .Work_Jobs), wav_word(system, .Work_Misses),
		              wav_word(system, .Work_Worst_Edges), wav_word(system, .Work_Hash))
	}
}

WAV_REFILL_BYTES :: 32

Wav_Refills :: struct {
	count, prefill, total_bytes, fetched_bytes, file_reads, sectors, live_sectors: u32,
	min_reserve, max_read, max_service: u32,
	media_sectors, live_media_sectors: u32,
	read_edges: u64,
}

summarize_refills :: proc(system: ^machine.Machine, view: ^Wav_Capture, path: string) -> (Wav_Refills, bool) {
	result := Wav_Refills{min_reserve = max(u32)}
	base := wav_word(system, .Trace_Base)
	result.count = wav_word(system, .Trace_Count)
	end := u64(base) + u64(result.count) * WAV_REFILL_BYTES
	if result.count <= 2 || result.count > 300 || end > u64(system.ram_bytes) {
		return result, false
	}
	log: strings.Builder
	defer strings.builder_destroy(&log)
	strings.write_string(&log, "offset_bytes\tbytes\tread_edges\tservice_edges\t" +
	                           "ring_before\tring_after\trefill\tread_bytes\n")
	for index in 0 ..< result.count {
		words: [8]u32
		for &word_value, field in words {
			pos := int(base + index * WAV_REFILL_BYTES) + field * 4
			word_value, _ = endian.get_u32(system.ram[pos:], .Little)
		}
		offset, bytes, read, service, room_before, room_after, refill, read_bytes :=
			words[0], words[1], words[2], words[3], words[4], words[5], words[6], words[7]
		if offset != result.total_bytes || bytes == 0 || service < read ||
		   refill != u32(index >= 2) || (read == 0) != (read_bytes == 0) {
			return result, false
		}
		sectors, media_sectors: u32
		if read_bytes != 0 {
			if offset != result.fetched_bytes {
				return result, false
			}
			result.fetched_bytes += read_bytes
			result.file_reads += 1
			misaligned := (view.data_offset + offset) % 512
			prefix := min(read_bytes, (512 - misaligned) % 512)
			sectors = (read_bytes - prefix) / 512
			media_sectors = (misaligned + read_bytes + 511) / 512
		}
		result.sectors += sectors
		result.media_sectors += media_sectors
		result.total_bytes += bytes
		if result.total_bytes > result.fetched_bytes {
			return result, false
		}
		result.read_edges += u64(read)
		if refill == 0 {
			result.prefill += bytes / 4
		} else {
			result.live_sectors += sectors
			result.live_media_sectors += media_sectors
			result.max_read = max(result.max_read, read)
			result.max_service = max(result.max_service, service)
			result.min_reserve = min(result.min_reserve, room_after)
		}
		fmt.sbprintfln(&log, "%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d",
		               offset, bytes, read, service, room_before, room_after, refill, read_bytes)
	}
	written := os.write_entire_file(path, transmute([]u8)strings.to_string(log)) == nil
	return result, written && result.total_bytes == view.goal * 4 &&
	       result.fetched_bytes == result.total_bytes && result.prefill == wav_word(system, .Prefill_Words)
}

report_wav :: proc(system: ^machine.Machine, trace: ^Wav_Trace, view: ^Wav_Capture, start: u64,
                   policy, layout, path, mode: string) -> bool {
	log, valid := summarize_refills(system, view, path)
	trial := policy == "trial"
	want := log.sectors if trial else 0
	span := view.last_edge - view.first_edge
	ideal_span := u64(view.goal - 1) * WAV_CLOCK / WAV_RATE
	ring_words := wav_word(system, .Ring_Words)
	if !valid || trace.disk_done != want || trace.disk_reads != want * 128 ||
	   trace.disk_writes != trace.disk_reads || trace.pcm_live == 0 || view.fifo_samples == 0 ||
	   span < ideal_span || span > ideal_span + 1 || ring_words == 0 ||
	   trace.controller_payload != log.media_sectors || trace.controller_live != log.live_media_sectors ||
	   (trial && trace.disk_live != log.live_sectors) {
		fmt.eprintfln("Inconsistent WAV trace. observed %v, refill-derived %v", trace, log)
		return false
	}
	jobs := wav_word(system, .Work_Jobs)
	hash := wav_word(system, .Work_Hash)
	misses := wav_word(system, .Work_Misses)
	if !valid_worker(mode, jobs, misses, hash) {
		fmt.eprintln("WAV workload checksum or counters invalid")
		return false
	}
	format := "%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%08x\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d"
	fmt.printf(format,
	           policy, layout, wav_word(system, .Chunk_Bytes), 4 * ring_words,
	           view.frames, log.prefill, log.count - 2, view.first_edge - start,
	           wav_word(system, .First_Publish_Edges), wav_word(system, .Elapsed_Edges),
	           span, view.hash, log.max_read, log.max_service, log.min_reserve, view.min_fifo,
	           view.min_steady_fifo, trace.disk_done, trace.disk_live, trace.pcm_live, trace.retired,
	           log.read_edges, (view.frames - 1) / ring_words, trace.controller_payload, trace.controller_live)
	fmt.printfln("\t%s\t%d\t%d\t%d\t%d\t%d\t%08x", mode, wav_word(system, .Staging_Bytes),
	             log.file_reads, jobs, misses, wav_word(system, .Work_Worst_Edges), hash)
	return true
}

valid_worker :: proc(mode: string, jobs, misses, hash: u32) -> bool {
	if mode != "load" {
		return jobs == 0 && misses == 0 && hash == 0
	}
	if jobs == 0 || jobs > 120 || misses > jobs {
		return false
	}
	sample := u32(0)
	expected := u32(2166136261)
	for _ in 0 ..< jobs * 4096 {
		sample += 0x9e3779b9
		expected = (expected ~ (sample ~ (sample >> 11))) * 16777619
	}
	return hash == expected
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
