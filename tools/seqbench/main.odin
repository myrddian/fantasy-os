/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package seqbench

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import "core:time"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

RESULT_BASE :: 0x1100
READY :: 1
RUNNING :: 2
DONE :: 3
FAILED :: 4
VERIFYING :: 5
BOOT_LIMIT :: u32(200_000_000)
RUN_LIMIT :: u32(80_000_000)

result_word :: proc(system: ^machine.Machine, index: int) -> u32 {
	value, _ := endian.get_u32(system.ram[RESULT_BASE + 4 * index:][:4], .Little)
	return value
}

run_batch :: proc(system: ^machine.Machine, budget: u32) -> (u32, u32, cpu.Event) {
	clocks, retired: u32
	event := cpu.cons32_machine_run(system.cpu_state, &system.ram[0], &system.rom[0], system.ram_bytes,
	                                 &system.devices[0], budget, 1, &clocks, &retired)
	return clocks, retired, event
}

advance :: proc(system: ^machine.Machine, budget: u32) -> bool {
	clocks, _, event := run_batch(system, budget)
	return clocks == budget && event != .Trapped
}

setup_file :: proc(system: ^machine.Machine, kernel, disk, command: string) -> bool {
	image, err := os.read_entire_file(kernel, context.allocator)
	if err != nil {
		return false
	}
	defer delete(image)
	if !machine.load_disk_file(system, disk) || !machine.load_native(system, image) ||
	   !advance(system, BOOT_LIMIT / 2) {
		return false
	}
	_, queued := machine.type_text(system, command)
	if !queued {
		return false
	}
	for _ in 0 ..< BOOT_LIMIT / 4096 {
		if result_word(system, 0) == READY {
			return true
		}
		if result_word(system, 0) == FAILED || !advance(system, 4096) {
			break
		}
	}
	return false
}

Trace :: struct {
	active, retired, disk_words, ram_words, done, pcm_words: u64,
	pcm_print, pcm_read: u64,
}

trace_edge :: proc(system: ^machine.Machine, metrics: ^Trace, measuring: bool) -> bool {
	if measuring && cpu.Phase(cpu.cons32_cpu_observe(system.cpu_state, .Phase)) != .Interrupt_Wait {
		metrics.active += 1
	}
	event: cpu.Event
	when cpu.ABI_VERSION >= 19 {
		bus: cpu.Machine_Bus_Report
		event = cpu.cons32_machine_step(system.cpu_state, &system.ram[0], &system.rom[0], system.ram_bytes,
		                                 &system.devices[0], &bus)
		if measuring && bus.source >= 2 && (bus.reply_high & 7) == 1 {
			if bus.command == .Read && bus.address < system.ram_bytes {
				channels, valid := machine.inspect_sequencer(system)
				channel := channels[bus.source - 2]
				if valid && channel.phase == 10 && channel.state != u32(machine.Sequencer_State.Stream_Bound) {
					metrics.pcm_words += 1
					switch result_word(system, 7) {
					case 1: metrics.pcm_print += 1
					case 2: metrics.pcm_read += 1
					}
				}
			} else if bus.command == .Read && bus.address >= 0xf0054000 && bus.address < 0xf0054200 {
				metrics.disk_words += 1
			} else if bus.command == .Write && bus.address < system.ram_bytes {
				metrics.ram_words += 1
				if metrics.ram_words % 128 == 0 {
					channels, valid := machine.inspect_sequencer(system)
					channel := channels[bus.source - 2]
					if valid && channel.system_kind == 1 && channel.progress == 128 &&
					   channel.state == u32(machine.Sequencer_State.Done) {
						metrics.done += 1
					}
				}
			}
		}
	} else {
		_, _, event = run_batch(system, 1)
	}
	if measuring && event == .Retired {
		metrics.retired += 1
	}
	return event != .Idle && event != .Trapped
}

Audio_Capture :: struct {
	samples: [8192]i16,
	frames: int,
	clocks: u64,
}

drive_file :: proc(system: ^machine.Machine, metrics: ^Trace, trace: bool,
                   audio: ^Audio_Capture = nil) -> (time.Duration, bool) {
	if !machine.send_mail(system, 1) {
		return 0, false
	}
	start := time.tick_now()
	elapsed: time.Duration
	step := u32(1) if trace else 1024
	for _ in 0 ..< RUN_LIMIT / step {
		phase := result_word(system, 0)
		if phase == DONE {
			return elapsed, true
		}
		if phase == FAILED {
			break
		}
		if trace {
			if !trace_edge(system, metrics, phase == RUNNING) {
				break
			}
		} else if !advance(system, step) {
			break
		}
		next := result_word(system, 0)
		if elapsed == 0 && (next == VERIFYING || next == DONE) {
			elapsed = time.tick_since(start)
			if audio != nil {
				audio.frames = machine.read_audio(system, audio.samples[:])
				audio.clocks = machine.inspect(system).clocks
			}
		}
	}
	return 0, false
}

file_main :: proc() -> bool {
	if len(os.args) != 7 {
		return false
	}
	trace := os.args[5] == "trace"
	command := fmt.tprintf("run seqfile %s\n", os.args[4])
	system: machine.Machine
	if !machine.init(&system) {
		return false
	}
	defer machine.destroy(&system)
	if !setup_file(&system, os.args[2], os.args[3], command) {
		return false
	}
	metrics: Trace
	elapsed, ok := drive_file(&system, &metrics, trace)
	if !ok {
		return false
	}
	bytes := result_word(&system, 4)
	fallback := os.args[4] == "unaligned" || os.args[4] == "native"
	sectors := u64(bytes / 512) if trace && os.args[6] == "trial" && !fallback else 0
	if metrics.done != sectors || metrics.disk_words != 128 * sectors || metrics.ram_words != 128 * sectors {
		fmt.eprintfln("Expected %d sector completions but saw %d", sectors, metrics.done)
		return false
	}
	fmt.printfln("file\t%d\t%s\t%s\t%d\t%d\t%d\t%08x\t%d\t%d\t%d\t%d\t%d\t%.3f\t%s",
	             cpu.ABI_VERSION, os.args[4], os.args[5], bytes,
	             result_word(&system, 1), result_word(&system, 2), result_word(&system, 3),
	             metrics.active, metrics.retired, metrics.disk_words, metrics.ram_words, metrics.done,
	             time.duration_milliseconds(elapsed) if !trace else 0, os.args[6])
	return true
}

sound_main :: proc() -> bool {
	if len(os.args) != 5 {
		return false
	}
	system: machine.Machine
	if !machine.init(&system) {
		return false
	}
	defer machine.destroy(&system)
	if !setup_file(&system, os.args[2], os.args[3], "run seqsnd\n") {
		return false
	}
	metrics: Trace
	audio: Audio_Capture
	_, ok := drive_file(&system, &metrics, true, &audio)
	if !ok {
		return false
	}
	nonzero, first: int
	hash := u32(2166136261)
	for frame in 0 ..< audio.frames {
		left, right := audio.samples[2 * frame], audio.samples[2 * frame + 1]
		if left == 0 && right == 0 {
			continue
		}
		if nonzero == 0 {
			first = frame
		}
		if frame != first + nonzero {
			fmt.eprintfln("Audio stopped within the clip at frame %d", frame)
			return false
		}
		nonzero += 1
		hash = (hash ~ u32(u16(left))) * 16777619
		hash = (hash ~ u32(u16(right))) * 16777619
	}
	if nonzero != 2047 {
		fmt.eprintfln("Expected 2047 nonzero frames but got %d", nonzero)
		return false
	}
	trial := os.args[4] == "trial"
	if hash != 0xb5cd5442 || metrics.pcm_words != (2047 if trial else 0) ||
	   metrics.done != (64 if trial else 0) || (trial && (metrics.pcm_print == 0 || metrics.pcm_read == 0)) {
		fmt.eprintln("PCM waveform or physical device service differs from the expected path")
		return false
	}
	onset := int(audio.clocks * 44100 / 16000000) - audio.frames + first + 1
	deadline_frame := i64((u64(result_word(&system, 6)) * 44100 + 15999999) / 16000000)
	fmt.printfln("snd\t%d\t%s\t%d\t%d\t%d\t%d\t%d\t%08x\t%d\t%d\t%d\t%08x\t%d\t%d\t%d\t%d",
	             cpu.ABI_VERSION, os.args[4], result_word(&system, 1), result_word(&system, 2),
	             result_word(&system, 3), result_word(&system, 4), nonzero, hash, metrics.pcm_words,
	             metrics.retired, metrics.active, result_word(&system, 5), i64(onset) - deadline_frame,
	             metrics.pcm_print, metrics.pcm_read, metrics.done)
	return true
}

main :: proc() {
	if len(os.args) >= 2 {
		if os.args[1] == "file" && file_main() {
			return
		}
		if os.args[1] == "snd" && sound_main() {
			return
		}
		if os.args[1] == "duel" && duel_main() {
			return
		}
		if os.args[1] == "stream" && stream_main() {
			return
		}
		if os.args[1] == "wav" && wav_main() {
			return
		}
		if os.args[1] == "tracker-pcm" && tracker_pcm_main() {
			return
		}
	}
	fmt.eprintln("Usage: cons32-seqbench file KERNEL DISK MODE trace|batch POLICY")
	fmt.eprintln("       cons32-seqbench snd KERNEL DISK POLICY")
	fmt.eprintln("       cons32-seqbench duel KERNEL DISK")
	fmt.eprintln("       cons32-seqbench stream KERNEL DISK MODE CHUNK POLICY TIMER_PHASE")
	fmt.eprintln("       cons32-seqbench wav KERNEL DISK CHUNK POLICY INPUT CAPTURE REFILLS LAYOUT")
	fmt.eprintln("       cons32-seqbench tracker-pcm KERNEL DISK ram|disk|direct REFERENCE CAPTURE")
	os.exit(1)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
