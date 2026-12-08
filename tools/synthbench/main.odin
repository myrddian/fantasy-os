/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package synthbench

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

RESULT :: 0x1100
READY :: 1
DONE :: 3
FAILED :: 4
SHORT_NOTES :: 7
MOTIF_STEPS :: 16
LONG_NOTES :: 8 * MOTIF_STEPS - 1
NOTE_INTERVAL :: 1_600_000
CAPTURE_START :: 69_000_000
PHRASE_ORIGIN :: 71_000_000

Transition :: struct {
	target, address, value: u32,
	commit, source:         u32,
	arm_seen:              u32,
	parked:                bool,
}

Trial :: struct {
	notes:                  []Transition,
	advanced, next:         int,
	active, retired:        u32,
	seq_reads, seq_writes:  u32,
	refused:                u32,
	pcm:                    [dynamic]i16,
}

word :: proc(system: ^machine.Machine, index: int) -> u32 {
	value, _ := endian.get_u32(system.ram[RESULT + 4 * index:][:4], .Little)
	return value
}

boot :: proc(system: ^machine.Machine, path, disk, command: string) -> bool {
	image, err := os.read_entire_file(path, context.allocator)
	if err != nil {
		return false
	}
	defer delete(image)
	if !machine.load_disk_file(system, disk) || !machine.load_native(system, image) {
		return false
	}
	warmed, reason := machine.run_until(system, 50_000_000)
	if reason != .Budget || warmed.clocks != 50_000_000 {
		return false
	}
	_, queued := machine.type_text(system, command)
	if !queued {
		return false
	}
	for _ in 0 ..< 55_000_000 / machine.MAX_CLOCKS {
		if count := word(system, 0); count == READY || count == FAILED {
			return count == READY
		}
		step, ok := machine.run_clocks(system, machine.MAX_CLOCKS)
		if !ok || step.clocks == 0 {
			return false
		}
	}
	return false
}

load_notes :: proc(system: ^machine.Machine, trial: ^Trial) {
	for &note, index in trial.notes {
		note.target = word(system, 8 + 3 * index)
		note.address = word(system, 9 + 3 * index)
		note.value = word(system, 10 + 3 * index)
	}
}

record_arms :: proc(system: ^machine.Machine, trial: ^Trial, clock: u32) {
	channels, ok := machine.inspect_sequencer(system)
	if !ok {
		return
	}
	for channel in channels {
		if channel.error != 0 {
			trial.refused = channel.error
		}
		if channel.wait == u32(machine.Sequencer_Wait.Timed) {
			for &note in trial.notes {
				if note.arm_seen == 0 && note.target != 0 && note.target == channel.target_low {
					note.arm_seen = clock
				}
			}
		}
	}
}

record_bus :: proc(trial: ^Trial, bus: cpu.Machine_Bus_Report, clock: u32) {
	response := (u64(bus.reply_high) << 32) | u64(bus.reply_low)
	if response & (cpu.BUS_READY | cpu.BUS_ERROR | cpu.BUS_REFUSED) != cpu.BUS_READY {
		return
	}
	if bus.source >= 2 {
		if bus.command == .Read {
			trial.seq_reads += 1
		} else if bus.command == .Write {
			trial.seq_writes += 1
		}
	}
	if bus.command != .Write || trial.next >= len(trial.notes) {
		return
	}
	note := &trial.notes[trial.next]
	if note.target != 0 && bus.address == note.address && bus.data == note.value {
		note.commit = clock
		note.source = bus.source
		trial.next += 1
	}
}

capture_audio :: proc(system: ^machine.Machine, trial: ^Trial) {
	buffer: [8192]i16
	frames := machine.read_audio(system, buffer[:])
	append(&trial.pcm, ..buffer[:2 * frames])
}

trace_phrase :: proc(system: ^machine.Machine, trial: ^Trial) -> bool {
	current := u32(cpu.cons32_cpu_observe(system.cpu_state, .Clocks))
	if current >= CAPTURE_START {
		return false
	}
	advance, reason := machine.run_until(system, CAPTURE_START - current)
	if reason != .Budget || advance.state.clocks != CAPTURE_START {
		return false
	}
	buffer: [8192]i16
	machine.read_audio(system, buffer[:])
	if !machine.send_mail(system, PHRASE_ORIGIN) {
		return false
	}
	capture_end := u32(0)
	limit := PHRASE_ORIGIN - CAPTURE_START + (len(trial.notes) + 1) * NOTE_INTERVAL + 1_000_000
	for edge in 1 ..= limit {
		phase := cpu.Phase(cpu.cons32_cpu_observe(system.cpu_state, .Phase))
		bus: cpu.Machine_Bus_Report
		event := cpu.cons32_machine_step(system.cpu_state, &system.ram[0], &system.rom[0],
			system.ram_bytes, &system.devices[0], &bus)
		if event == .Idle || event == .Trapped {
			return false
		}
		trial.advanced = edge
		trial.active += u32(phase != .Interrupt_Wait)
		trial.retired += u32(event == .Retired)
		clock := CAPTURE_START + u32(edge)
		if trial.notes[0].target == 0 && word(system, 1) != 0 {
			load_notes(system, trial)
			capture_end = word(system, 6)
		}
		if trial.next < len(trial.notes) && trial.notes[trial.next].target == clock {
			trial.notes[trial.next].parked = phase == .Interrupt_Wait
		}
		record_bus(trial, bus, clock)
		if edge % 4096 == 0 {
			record_arms(system, trial, clock)
		}
		if clock == capture_end || (edge % 4096 == 0 && (capture_end == 0 || clock < capture_end)) {
			capture_audio(system, trial)
		}
		if status := word(system, 0); status == DONE || status == FAILED {
			return status == DONE && trial.next == len(trial.notes) && trial.refused == 0
		}
	}
	return false
}

verify :: proc(trial: ^Trial, mode, load: string, long: bool) -> bool {
	timed_count: u32
	for note, index in trial.notes {
		boundary := long && (index + 1) % MOTIF_STEPS == 0
		timed := mode == "list" || (mode == "library" && !boundary)
		timed_count += u32(timed)
		source_ok := note.source >= 2 && note.commit - note.target <= 3 &&
		             note.arm_seen != 0 && note.arm_seen < note.target if timed else note.source == 1
		if note.commit < note.target || !source_ok ||
		   (load == "busy" && note.parked) || (load == "sleep" && !note.parked) {
			fmt.eprintfln("Unexpected transition %d: %v", index + 1, note)
			return false
		}
	}
	return trial.seq_writes == timed_count && (timed_count != 0 || trial.seq_reads == 0)
}

write_capture :: proc(path: string, pcm: []i16) -> (int, bool) {
	data := make([]u8, 2 * len(pcm))
	defer delete(data)
	nonzero := 0
	for i in 0 ..< len(pcm) / 2 {
		nonzero += int(pcm[2 * i] != 0 || pcm[2 * i + 1] != 0)
	}
	for sample, index in pcm {
		endian.put_u16(data[2 * index:][:2], .Little, u16(sample))
	}
	return nonzero, os.write_entire_file(path, data) == nil
}

run :: proc() -> bool {
	long := len(os.args) == 7 && os.args[6] == "long"
	if len(os.args) != 6 && !long {
		return false
	}
	path, disk, mode, load, pcm_path := os.args[1], os.args[2], os.args[3], os.args[4], os.args[5]
	if (mode != "cpu" && mode != "library" && mode != "list") ||
	   (load != "sleep" && load != "busy") {
		return false
	}
	system: machine.Machine
	if !machine.init(&system) {
		return false
	}
	defer machine.destroy(&system)
	command := fmt.tprintf("run qsynth %s %s\n", mode, load)
	if !boot(&system, path, disk, command) {
		fmt.eprintln("Guest did not reach its ready marker")
		return false
	}
	trial := Trial{notes = make([]Transition, LONG_NOTES if long else SHORT_NOTES)}
	defer delete(trial.notes)
	defer delete(trial.pcm)
	if !trace_phrase(&system, &trial) || !verify(&trial, mode, load, long) {
		fmt.eprintfln("Guest status %d, failure line %d, %d matches, sequencer error %d",
			word(&system, 0), word(&system, 3), trial.next, trial.refused)
		return false
	}
	nonzero, saved := write_capture(pcm_path, trial.pcm[:])
	if !saved || nonzero < 20_000 {
		return false
	}
	fmt.printfln("summary\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d",
		mode, load, trial.advanced, trial.active, trial.retired, word(&system, 2), word(&system, 4),
		word(&system, 5), trial.seq_reads, trial.seq_writes, len(trial.pcm) / 2, nonzero)
	for note, index in trial.notes {
		lead := 0 if note.arm_seen == 0 else int(note.target) - int(note.arm_seen)
		fmt.printfln("transition\t%s\t%s\t%d\t%08x\t%08x\t%d\t%d\t%d\t%d\t%d\t%d",
			mode, load, index + 1, note.address, note.value, note.target, note.commit,
			note.commit - note.target, note.source, lead, int(note.parked))
	}
	return true
}

main :: proc() {
	if !run() {
		fmt.eprintln("Usage: cons32-synthbench KERNEL DISK cpu|library|list sleep|busy PCM_OUTPUT [long]")
		os.exit(1)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
