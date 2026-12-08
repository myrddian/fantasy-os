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

WAV_CLOCK :: 16_000_000
WAV_RATE :: 44_100
WAV_BUDGET :: 4096
WAV_LIMIT :: 250_000_000

Wav_Field :: enum int {
	Phase, Error_Line, Ring_Base, Ring_Words, Pcm_Channel, Chunk_Bytes, Data_Offset,
	Data_Bytes, Read_Active, Trace_Base, Trace_Count, Prefill_Words, Published_Words,
	First_Publish_Edges, Elapsed_Edges, Staging_Bytes, Work_Jobs, Work_Misses, Work_Worst_Edges, Work_Hash,
}

Wav_Capture :: struct {
	input, output: []u8,
	data_offset, frames, goal, hash: u32,
	first_edge, last_edge: u64,
	min_fifo, min_steady_fifo, fifo_samples: u32,
}

wav_word :: proc(system: ^machine.Machine, field: Wav_Field) -> u32 {
	return result_word(system, int(field))
}

when cpu.ABI_VERSION >= 19 {
	wav_peek :: proc(system: ^machine.Machine, address: u32) -> u32 {
		value: u32
		ok := cpu.cons32_machine_seq_peek(system.cpu_state, &system.devices[0], address, &value)
		return value if ok != 0 else 0
	}

	wav_master :: proc(value: u16) -> i16 {
		return i16((i32(i16(value)) * 255) >> 8)
	}

	wav_capture :: proc(system: ^machine.Machine, view: ^Wav_Capture) -> bool {
		pcm: [128]i16
		count := machine.read_audio(system, pcm[:])
		if count >= len(pcm) / 2 {
			return false
		}
		last := wav_peek(system, 0xf005e004)
		for index in 0 ..< count {
			left, right := pcm[2 * index], pcm[2 * index + 1]
			if (view.frames == 0 || view.frames == view.goal) && left == 0 && right == 0 {
				continue
			}
			if view.frames >= view.goal {
				fmt.eprintln("Audio continued beyond the WAV data")
				return false
			}
			offset := view.data_offset + 4 * view.frames
			input_left, _ := endian.get_u16(view.input[offset:], .Little)
			input_right, _ := endian.get_u16(view.input[offset + 2:], .Little)
			if left != wav_master(input_left) || right != wav_master(input_right) {
				fmt.eprintfln("Frame %d expected %d/%d but received %d/%d", view.frames,
				              wav_master(input_left), wav_master(input_right), left, right)
				return false
			}
			edge := (u64(last - u32(count) + u32(index) + 1) * WAV_CLOCK + WAV_RATE - 1) / WAV_RATE
			if view.frames == 0 {
				view.first_edge = edge
			}
			view.last_edge = edge
			packed := u32(u16(left)) | u32(u16(right)) << 16
			endian.put_u32(view.output[offset:], .Little, packed)
			view.hash = (view.hash ~ packed) * 16777619
			view.frames += 1
		}
		if view.frames != 0 && view.frames < view.goal {
			fifo := wav_peek(system, 0xf005e00c)
			view.min_fifo = min(view.min_fifo, fifo)
			if view.goal - view.frames > 256 {
				view.min_steady_fifo = min(view.min_steady_fifo, fifo)
			}
			view.fifo_samples += 1
			if wav_peek(system, 0xf005e014) != 0 {
				fmt.eprintfln("PCM ingress underrun after %d captured frames", view.frames)
				return false
			}
		}
		return true
	}

	wav_run :: proc(system: ^machine.Machine, view: ^Wav_Capture, trace: ^Wav_Trace) -> bool {
		previous: [2 * machine.SAMPLE_CAPACITY]i16
		machine.read_audio(system, previous[:])
		if !machine.send_mail(system, 1) {
			return false
		}
		for elapsed := 0; elapsed < WAV_LIMIT; elapsed += WAV_BUDGET {
			switch wav_word(system, .Phase) {
			case DONE: return view.frames == view.goal && wav_peek(system, 0xf005e014) == 0
			case FAILED:
				fmt.eprintfln("WAV guest failed on line %d after %d captured frames and %d chunks",
				              wav_word(system, .Error_Line), view.frames, wav_word(system, .Trace_Count))
				return false
			}
			if wav_word(system, .Read_Active) != 0 {
				if !wav_read_window(system, trace, view.frames != 0) {
					return false
				}
			} else {
				clocks, retired, event := run_batch(system, WAV_BUDGET)
				if clocks != WAV_BUDGET || event == .Trapped {
					return false
				}
				trace.retired += u64(retired)
			}
			if !wav_capture(system, view) {
				wav_failure_state(system)
				return false
			}
		}
		return false
	}
}

wav_main :: proc() -> bool {
	when cpu.ABI_VERSION >= 19 {
		if len(os.args) < 10 || len(os.args) > 11 || (os.args[5] != "trial" && os.args[5] != "native") ||
		   (os.args[9] != "aligned" && os.args[9] != "standard") {
			return false
		}
		mode := os.args[10] if len(os.args) == 11 else "default"
		if mode != "default" && mode != "early" && mode != "ahead" && mode != "load" {
			return false
		}
		input, err := os.read_entire_file(os.args[6], context.allocator)
		if err != nil {
			return false
		}
		defer delete(input)
		offset := u32(512) if os.args[9] == "aligned" else 44
		if len(input) <= int(offset) || (len(input) - int(offset)) % 4 != 0 {
			return false
		}
		output := make([]u8, len(input))
		defer delete(output)
		copy(output[:offset], input[:offset])
		view := Wav_Capture{
			input = input, output = output, data_offset = offset, goal = u32(len(input) - int(offset)) / 4,
			hash = 2166136261, min_fifo = max(u32), min_steady_fifo = max(u32),
		}
		system: machine.Machine
		if !machine.init(&system) {
			return false
		}
		defer machine.destroy(&system)
		if !setup_file(&system, os.args[2], os.args[3], fmt.tprintf("run seqwav %s %s\n", os.args[4], mode)) {
			fmt.eprintln("WAV guest did not reach READY")
			return false
		}
		start := machine.inspect(&system).clocks
		data_start, _ := endian.get_u32(system.devices[cpu.DISK_OFFSET + 28:], .Little)
		trace := Wav_Trace{data_start = data_start}
		if !wav_run(&system, &view, &trace) || wav_word(&system, .Data_Offset) != offset ||
		   wav_word(&system, .Data_Bytes) != 4 * view.goal ||
		   wav_word(&system, .Published_Words) != view.goal {
			return false
		}
		if !report_wav(&system, &trace, &view, start, os.args[5], os.args[9], os.args[8], mode) {
			return false
		}
		return os.write_entire_file(os.args[7], output) == nil
	} else {
		return false
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
