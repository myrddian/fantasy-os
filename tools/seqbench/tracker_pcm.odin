/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package seqbench

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

TRACKER_WAVE_HEADER :: 44
TRACKER_PRIMED :: 5

Tracker_PCM_Field :: enum int {
	Phase, Error_Line, Channel, Ring_Bytes, Staging_Bytes, Refills, Read_Edges, Copy_Edges,
}

Tracker_PCM :: struct {
	reference, rendered: []u8,
	frames, goal, min_fifo, head_peak, tail_peak: u32,
	bank, prep_read, prep_copy: u32,
	prep_edges, prep_retired, prep_dispatches: u64,
	play_edges, play_retired, play_dispatches: u64,
}

tracker_word :: proc(system: ^machine.Machine, field: Tracker_PCM_Field) -> u32 {
	return result_word(system, int(field))
}

tracker_observe :: proc(system: ^machine.Machine, field: cpu.Signal) -> u64 {
	return cpu.cons32_cpu_observe(system.cpu_state, field)
}

when cpu.ABI_VERSION >= 19 {
	tracker_read_audio :: proc(system: ^machine.Machine, replay: ^Tracker_PCM, record: bool) -> bool {
		pcm: [128]i16
		count := machine.read_audio(system, pcm[:])
		if !record {
			return true
		}
		if count == len(pcm) / 2 || replay.frames + u32(count) > replay.goal {
			return false
		}
		for index in 0 ..< 2 * count {
			offset := TRACKER_WAVE_HEADER + 4 * replay.frames + 2 * u32(index)
			expected, _ := endian.get_u16(replay.reference[offset:], .Little)
			actual := u16(pcm[index])
			if actual != expected {
				fmt.eprintfln("Tracker frame %d side %d expected %d, received %d",
				              replay.frames + u32(index / 2), index % 2, i16(expected), pcm[index])
				return false
			}
			endian.put_u16(replay.rendered[offset:], .Little, actual)
		}
		replay.frames += u32(count)
		return true
	}

	tracker_prepare :: proc(system: ^machine.Machine, replay: ^Tracker_PCM) -> bool {
		start := tracker_observe(system, .Clocks)
		native := tracker_observe(system, .Native_Count)
		if !machine.send_mail(system, 1) {
			return false
		}
		for _ in 0 ..< BOOT_LIMIT / WAV_BUDGET {
			phase := tracker_word(system, .Phase)
			if phase == TRACKER_PRIMED {
				replay.bank = 0xf005e100 + 0x80 * tracker_word(system, .Channel)
				replay.prep_read = tracker_word(system, .Read_Edges)
				replay.prep_copy = tracker_word(system, .Copy_Edges)
				replay.prep_edges = tracker_observe(system, .Clocks) - start
				replay.prep_dispatches = tracker_observe(system, .Native_Count) - native
				old_audio: [2 * machine.SAMPLE_CAPACITY]i16
				machine.read_audio(system, old_audio[:])
				return true
			}
			clocks, retired, event := run_batch(system, WAV_BUDGET)
			if phase == FAILED || clocks != WAV_BUDGET || event == .Trapped {
				return false
			}
			replay.prep_retired += u64(retired)
		}
		return false
	}

	tracker_start :: proc(system: ^machine.Machine, replay: ^Tracker_PCM) -> (u32, u64, bool) {
		if !machine.send_mail(system, 1) {
			return 0, 0, false
		}
		for _ in 0 ..< 160_000 {
			native := tracker_observe(system, .Native_Count)
			clocks, retired, event := run_batch(system, 1)
			if tracker_word(system, .Phase) == FAILED || clocks != 1 || event == .Trapped {
				return 0, 0, false
			}
			state := wav_peek(system, replay.bank + 0x28) & 0xff
			tracker_ring(system, replay)
			playing := state >= u32(machine.Sequencer_State.Playing)
			if !tracker_read_audio(system, replay, playing) {
				return 0, 0, false
			}
			if playing {
				replay.play_retired = u64(retired)
				return wav_peek(system, 0xf005e004), native, replay.frames == 1
			}
			replay.prep_edges += 1
			replay.prep_retired += u64(retired)
			replay.prep_dispatches += tracker_observe(system, .Native_Count) - native
		}
		return 0, 0, false
	}

	tracker_ring :: proc(system: ^machine.Machine, replay: ^Tracker_PCM) {
		// Terminal state clears the ring counters. Observe them while the stream is still live.
		replay.head_peak = max(replay.head_peak, wav_peek(system, replay.bank + 0x44))
		replay.tail_peak = max(replay.tail_peak, wav_peek(system, replay.bank + 0x48))
	}

	tracker_play :: proc(system: ^machine.Machine, replay: ^Tracker_PCM) -> bool {
		index, native, ok := tracker_start(system, replay)
		if !ok {
			return false
		}
		// End one edge before the next sample. Include the first sample-producing edge.
		next_sample := (u64(index + replay.goal) * WAV_CLOCK + WAV_RATE - 1) / WAV_RATE
		start := tracker_observe(system, .Clocks)
		if next_sample <= start {
			return false
		}
		for left := next_sample - start - 1; left > 0; {
			budget := u32(min(left, WAV_BUDGET))
			clocks, retired, event := run_batch(system, budget)
			if clocks != budget || event == .Trapped || !tracker_read_audio(system, replay, true) {
				return false
			}
			replay.play_retired += u64(retired)
			tracker_ring(system, replay)
			if replay.goal - replay.frames > 256 {
				replay.min_fifo = min(replay.min_fifo, wav_peek(system, 0xf005e00c))
			}
			left -= u64(clocks)
		}
		replay.play_edges = next_sample - start
		replay.play_dispatches = tracker_observe(system, .Native_Count) - native
		return replay.frames == replay.goal && wav_peek(system, replay.bank + 0x28) == u32(machine.Sequencer_State.Done) &&
		       replay.head_peak == replay.goal && replay.tail_peak == replay.goal && wav_peek(system, 0xf005e014) == 0
	}

	tracker_cleanup :: proc(system: ^machine.Machine) -> bool {
		for _ in 0 ..< 1_000_000 / WAV_BUDGET {
			phase := tracker_word(system, .Phase)
			if phase == DONE {
				return true
			}
			if phase == FAILED || !advance(system, WAV_BUDGET) {
				return false
			}
		}
		return false
	}

	tracker_report :: proc(system: ^machine.Machine, replay: Tracker_PCM, mode: string) {
		fmt.printfln("%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d", mode,
		             replay.frames, replay.frames * 4, tracker_word(system, .Ring_Bytes),
		             tracker_word(system, .Staging_Bytes), tracker_word(system, .Refills),
		             replay.prep_edges, replay.prep_retired, replay.prep_dispatches, replay.prep_read,
		             replay.prep_copy, replay.play_edges, replay.play_retired, replay.play_dispatches,
		             tracker_word(system, .Read_Edges) - replay.prep_read,
		             tracker_word(system, .Copy_Edges) - replay.prep_copy,
		             replay.min_fifo if replay.min_fifo != max(u32) else 0, replay.head_peak)
	}
}

tracker_pcm_main :: proc() -> bool {
	when cpu.ABI_VERSION >= 19 {
		if len(os.args) != 7 || (os.args[4] != "ram" && os.args[4] != "disk" && os.args[4] != "direct") {
			return false
		}
		reference, err := os.read_entire_file(os.args[5], context.allocator)
		if err != nil {
			return false
		}
		defer delete(reference)
		payload := len(reference) - TRACKER_WAVE_HEADER
		if payload < 4 || payload % 4 != 0 || payload > int(max(i32)) {
			return false
		}
		rendered := make([]u8, len(reference))
		defer delete(rendered)
		copy(rendered[:TRACKER_WAVE_HEADER], reference[:TRACKER_WAVE_HEADER])
		replay := Tracker_PCM{reference = reference, rendered = rendered, goal = u32(payload / 4), min_fifo = max(u32)}
		system: machine.Machine
		if !machine.init(&system) {
			return false
		}
		defer machine.destroy(&system)
		mode := os.args[4]
		if !setup_file(&system, os.args[2], os.args[3], fmt.tprintf("run trkpcm %s\n", mode)) ||
		   !tracker_prepare(&system, &replay) || !tracker_play(&system, &replay) || !tracker_cleanup(&system) {
			fmt.eprintfln("Tracker PCM failed at guest line %d, phase %d, %d captured, peak ring %d/%d",
			              tracker_word(&system, .Error_Line), tracker_word(&system, .Phase), replay.frames,
			              replay.head_peak, replay.tail_peak)
			return false
		}
		if os.write_entire_file(os.args[6], rendered) != nil {
			return false
		}
		tracker_report(&system, replay, mode)
		return true
	} else {
		return false
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
