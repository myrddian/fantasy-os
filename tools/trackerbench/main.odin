/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package trackerbench

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

CAPTURE_START :: 96_000_000
CAPTURE_EDGES :: 96_000_000
SAMPLE_RATE :: 44_100
CLOCK_RATE :: 16_000_000
MIN_TICK_EDGES :: 40_000_000 / 255
RESULT :: 0x1100
READY :: 1
RUNNING :: 2
DONE :: 3
FAILED :: 4
SAMPLE_BASE :: 0xf005b100
VOICE_BASE :: 0xf005b400
SAMPLE_COUNTER :: 0xf005e004

Field :: enum int {Phase, Error, Load_Edges, Ready_Edge, Update, Deadline_Low, Deadline_High, Song_End}

Trial :: struct {
	pcm:                    [dynamic]i16,
	stores, updates:        strings.Builder,
	count, writes, voices:  u32,
	active, retired:        u64,
	deadline, dispatches:   u64,
	live:                   Live_Trace,
}

word :: proc(system: ^machine.Machine, field: Field) -> u32 {
	start := RESULT + 4 * int(field)
	value, _ := endian.get_u32(system.ram[start:][:4], .Little)
	return value
}

boot :: proc(system: ^machine.Machine, kernel, disk, command: string) -> bool {
	image, err := os.read_entire_file(kernel, context.allocator)
	if err != nil {
		return false
	}
	defer delete(image)
	if !machine.load_disk_file(system, disk) || !machine.load_native(system, image) {
		return false
	}
	_, reason := machine.run_until(system, 50_000_000)
	if reason != .Budget {
		return false
	}
	_, queued := machine.type_text(system, command)
	if !queued {
		return false
	}
	for clock := u32(50_000_000); clock < CAPTURE_START; {
		if word(system, .Phase) == FAILED {
			fmt.eprintfln("Tracker load failed at guest line %d", word(system, .Error))
			return false
		}
		if word(system, .Phase) == READY {
			advance, stopped := machine.run_until(system, CAPTURE_START - clock)
			return stopped == .Budget && advance.state.clocks == CAPTURE_START
		}
		step, ok := machine.run_clocks(system, machine.MAX_CLOCKS)
		if !ok || step.clocks != machine.MAX_CLOCKS {
			return false
		}
		clock += u32(step.clocks)
	}
	return false
}

observe_update :: proc(system: ^machine.Machine, trial: ^Trial, clock: u32, selected: bool) -> bool {
	update := word(system, .Update)
	if update == trial.count {
		return true
	}
	deadline := u64(word(system, .Deadline_High)) << 32 | u64(word(system, .Deadline_Low))
	lead := 128 if selected else 0
	if update != trial.count + 1 || deadline <= trial.deadline || deadline > u64(clock) + u64(lead) ||
	   u64(clock) >= deadline + MIN_TICK_EDGES {
		return false
	}
	trial.deadline = deadline
	trial.count = update
	fmt.sbprintfln(&trial.updates, "%d\t%d\t%d", update, deadline, clock)
	return true
}

observe_store :: proc(system: ^machine.Machine, trial: ^Trial, bus: cpu.Machine_Bus_Report, clock: u32) -> bool {
	flags := u64(bus.reply_high) << 32
	if bus.command != .Write || flags & cpu.BUS_READY == 0 {
		return true
	}
	if VOICE_BASE <= bus.address && bus.address < VOICE_BASE + 8 * 64 {
		return false
	}
	if bus.address < SAMPLE_BASE || bus.address >= SAMPLE_BASE + 8 * 64 {
		return true
	}
	if flags & (cpu.BUS_ERROR | cpu.BUS_REFUSED) != 0 || bus.source != 1 || bus.lanes != 15 {
		return false
	}
	if word(system, .Phase) != RUNNING || (trial.count != 0 && u64(clock) - trial.deadline >= MIN_TICK_EDGES) {
		return false
	}
	index := bus.address - SAMPLE_BASE
	if index % 64 >= 32 {
		return false
	}
	if index % 64 == 28 && bus.data & 1 != 0 {
		trial.voices |= 1 << (index / 64)
	}
	actual_sample: u32
	if cpu.cons32_machine_seq_peek(system.cpu_state, &system.devices[0], SAMPLE_COUNTER, &actual_sample) == 0 ||
	   u64(actual_sample) != u64(clock) * SAMPLE_RATE / CLOCK_RATE {
		return false
	}
	before := u64(clock - 1) * SAMPLE_RATE / CLOCK_RATE
	fmt.sbprintfln(&trial.stores, "%d\t%d\t%d\t%d\t%08x\t%08x\t%d", clock, before, trial.count,
		trial.deadline, bus.address, bus.data, bus.source)
	trial.writes += 1
	return true
}

sequence_unused :: proc(system: ^machine.Machine) -> bool {
	channels, available := machine.inspect_sequencer(system)
	if !available {
		return false
	}
	for channel in channels {
		if channel.generation != 0 || channel.state != u32(machine.Sequencer_State.Idle) {
			return false
		}
	}
	return true
}

collect :: proc(system: ^machine.Machine, trial: ^Trial, selected: bool) -> bool {
	old_pcm: [2 * machine.SAMPLE_CAPACITY]i16
	machine.read_audio(system, old_pcm[:])
	if !sequence_unused(system) || !machine.send_mail(system, CAPTURE_START + CAPTURE_EDGES) {
		return false
	}
	initial_dispatches := cpu.cons32_cpu_observe(system.cpu_state, .Native_Count)
	for delta in 1 ..= CAPTURE_EDGES {
		phase := cpu.Phase(cpu.cons32_cpu_observe(system.cpu_state, .Phase))
		trial.active += u64(phase != .Interrupt_Wait)
		bus: cpu.Machine_Bus_Report
		event := cpu.cons32_machine_step(system.cpu_state, &system.ram[0], &system.rom[0],
			system.ram_bytes, &system.devices[0], &bus)
		if event == .Trapped || event == .Idle || (!selected && bus.source > 1) {
			return false
		}
		trial.retired += u64(event == .Retired)
		clock := CAPTURE_START + u32(delta)
		if !observe_update(system, trial, clock, selected) || !observe_store(system, trial, bus, clock) {
			return false
		}
		if selected && !observe_live(system, &trial.live, bus, clock) {
			fmt.eprintfln("Unexpected sample list state at edge %d", clock)
			return false
		}
		if delta % 4096 == 0 || delta == CAPTURE_EDGES {
			frames := machine.read_audio(system, old_pcm[:])
			append(&trial.pcm, ..old_pcm[:2 * frames])
			if word(system, .Phase) == FAILED {
				return false
			}
		}
	}
	trial.dispatches = cpu.cons32_cpu_observe(system.cpu_state, .Native_Count) - initial_dispatches
	return len(trial.pcm) == 2 * SAMPLE_RATE * (CAPTURE_EDGES / CLOCK_RATE) && trial.writes > 0 &&
	       (selected || sequence_unused(system))
}

write_capture :: proc(trial: ^Trial, output: string) -> (int, int, int, bool) {
	first := -1
	nonzero, peak: int
	data := make([]u8, len(trial.pcm) * 2)
	defer delete(data)
	for index in 0 ..< len(trial.pcm) / 2 {
		left, right := int(trial.pcm[2 * index]), int(trial.pcm[2 * index + 1])
		peak = max(peak, left, right, -left, -right)
		if left != 0 || right != 0 {
			if first < 0 {
				first = index
			}
			nonzero += 1
		}
	}
	for sample, index in trial.pcm {
		endian.put_u16(data[2 * index:][:2], .Little, u16(sample))
	}
	return first, nonzero, peak, os.write_entire_file(fmt.tprintf("%s/cpu-tracker.pcm", output), data) == nil
}

run :: proc() -> bool {
	if (len(os.args) != 5 && len(os.args) != 6) || (os.args[4] != "cpu" && os.args[4] != "list") {
		return false
	}
	kernel, disk, output := os.args[1], os.args[2], os.args[3]
	command := "run modbench\n"
	if len(os.args) == 6 {
		command = fmt.tprintf("%s\n", os.args[5])
	}
	system: machine.Machine
	if !machine.init(&system) {
		return false
	}
	defer machine.destroy(&system)
	if !boot(&system, kernel, disk, command) {
		fmt.eprintln("Tracker guest did not reach READY before the capture window")
		return false
	}
	trial: Trial
	defer delete(trial.pcm)
	defer strings.builder_destroy(&trial.stores)
	defer strings.builder_destroy(&trial.updates)
	defer strings.builder_destroy(&trial.live.commits)
	strings.write_string(&trial.stores, "ready_edge\tsample_before\tupdate\tintended_edge\taddress\tvalue\tsource\n")
	strings.write_string(&trial.updates, "update\tintended_edge\tfirst_observed_edge\n")
	strings.write_string(&trial.live.commits, "edge\tchannel\tgeneration\tprogress\tpc\tcount\tstores\n")
	if !collect(&system, &trial, os.args[4] == "list") {
		fmt.eprintfln("Capture failed at guest edge %d, guest error line %d, update %d, writes %d",
			cpu.cons32_cpu_observe(system.cpu_state, .Clocks), word(&system, .Error), trial.count, trial.writes)
		return false
	}
	first, nonzero, peak, ok := write_capture(&trial, output)
	phase := word(&system, .Phase)
	if !ok || first < 0 || (phase != RUNNING && phase != DONE) {
		return false
	}
	path := fmt.tprintf("%s/cpu-tracker-writes.tsv", output)
	if os.write_entire_file(path, transmute([]u8)strings.to_string(trial.stores)) != nil {
		return false
	}
	path = fmt.tprintf("%s/cpu-tracker-updates.tsv", output)
	if os.write_entire_file(path, transmute([]u8)strings.to_string(trial.updates)) != nil {
		return false
	}
	path = fmt.tprintf("%s/tracker-list-batches.tsv", output)
	if os.write_entire_file(path, transmute([]u8)strings.to_string(trial.live.commits)) != nil {
		return false
	}
	fmt.println("capture_start\twindow_edges\tload_edges\tready_edge\tsong_end_edge\tframes\tfirst_nonzero_frame\t" +
		"nonzero_frames\tpeak\tretired_microwords\tnative_dispatches\tactive_edges\tupdates\t" +
	            "sample_control_writes\tvoice_mask\tend_phase\tlist_jobs\tcommitted_batches\t" +
	            "batch_writes\tlist_faults\tfirst_list_start_edge")
	fmt.printfln("%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%02x\t%d\t%d\t%d\t%d\t%d\t%d",
		CAPTURE_START, CAPTURE_EDGES, word(&system, .Load_Edges), word(&system, .Ready_Edge),
		word(&system, .Song_End), len(trial.pcm) / 2, first, nonzero, peak, trial.retired,
		trial.dispatches, trial.active, trial.count, trial.writes, trial.voices, phase, trial.live.jobs,
		trial.live.batches, trial.live.stores, trial.live.faults, trial.live.first_start)
	return true
}

main :: proc() {
	if !run() {
		fmt.eprintln("Usage: cons32-trackerbench KERNEL DISK OUTPUT_DIR cpu|list [GUEST_COMMAND]")
		os.exit(1)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
