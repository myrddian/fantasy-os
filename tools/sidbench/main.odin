/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package sidbench

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

RESULT :: 0x1100
EVENTS :: 0x1200
MAX_EVENTS :: 192
VOICE_CONTROL :: 0xf005b408
CAPTURE_START :: 82_000_000
ORIGIN :: 84_000_000
TAIL :: 1_600_000
LIMIT :: 128_000_000
READY :: 1
RUNNING :: 2
DONE :: 3
FAILED :: 4

Field :: enum int {
	Phase, Line, Count, End, Setup, Service, Calls, Catalog, Initial_Service,
}

Transition :: struct {
	target, address, value: u32,
	ready, source:          u32,
	parked:                 bool,
}

Run :: struct {
	events:                    [MAX_EVENTS]Transition,
	count, next:               int,
	until:                     u32,
	active, retired:           u32,
	list_reads, list_writes:   u32,
	seq_events, cpu_events:    u32,
	min_delay, max_delay:      u32,
	first_gate, unexpected:    u32,
	pcm:                       [dynamic]i16,
}

ram_word :: proc(system: ^machine.Machine, address: int) -> u32 {
	word, _ := endian.get_u32(system.ram[address:][:4], .Little)
	return word
}

field :: proc(system: ^machine.Machine, member: Field) -> u32 {
	return ram_word(system, RESULT + 4 * int(member))
}

boot :: proc(system: ^machine.Machine, image_path, disk, command: string) -> bool {
	image, error := os.read_entire_file(image_path, context.allocator)
	if error != nil {
		return false
	}
	defer delete(image)
	if !machine.load_disk_file(system, disk) || !machine.load_native(system, image) {
		return false
	}
	warm, reason := machine.run_until(system, 50_000_000)
	if reason != .Budget || warm.clocks != 50_000_000 {
		return false
	}
	_, queued := machine.type_text(system, command)
	if !queued {
		return false
	}
	for _ in 0 ..< (CAPTURE_START - 50_000_000) / 4096 {
		switch field(system, .Phase) {
		case READY: return true
		case FAILED: return false
		}
		step, ok := machine.run_clocks(system, 4096)
		if !ok || step.clocks != 4096 {
			return false
		}
	}
	return false
}

load_events :: proc(system: ^machine.Machine, run: ^Run) -> bool {
	run.count = int(field(system, .Count))
	if run.count <= 0 || run.count > MAX_EVENTS {
		return false
	}
	last := u32(ORIGIN)
	for &event, i in run.events[:run.count] {
		address := EVENTS + i * 12
		event.target = ram_word(system, address)
		event.address = ram_word(system, address + 4)
		event.value = ram_word(system, address + 8)
		if event.target <= last || event.address < 0xf005b400 || event.address > 0xf005b41c {
			return false
		}
		last = event.target
	}
	run.until = last + TAIL
	return last == field(system, .End) && run.until < LIMIT
}

observe_bus :: proc(run: ^Run, bus: cpu.Machine_Bus_Report, clock: u32) {
	if (bus.reply_high & 7) != 1 {
		return
	}
	if bus.source >= 2 {
		run.list_reads += u32(bus.command == .Read)
		run.list_writes += u32(bus.command == .Write)
	}
	if run.first_gate == 0 && clock >= ORIGIN && bus.source == 1 && bus.command == .Write &&
	   bus.address == VOICE_CONTROL && (bus.data & 1) != 0 {
		run.first_gate = clock
	}
	if run.next >= run.count || bus.command != .Write {
		return
	}
	event := &run.events[run.next]
	if clock >= event.target && bus.address == event.address && bus.data == event.value {
		event.ready = clock
		event.source = bus.source
		run.next += 1
	} else if clock >= run.events[0].target &&
	          (bus.address == 0xf005b400 || bus.address == 0xf005b404 ||
	           bus.address == VOICE_CONTROL || bus.address == 0xf005b414) {
		run.unexpected += 1
	}
}

capture :: proc(system: ^machine.Machine, run: ^Run) {
	buffer: [2 * machine.SAMPLE_CAPACITY]i16
	count := machine.read_audio(system, buffer[:])
	append(&run.pcm, ..buffer[:2 * count])
}

start_capture :: proc(system: ^machine.Machine) -> bool {
	start := machine.inspect(system).clocks
	if start >= CAPTURE_START {
		return false
	}
	advance, reason := machine.run_until(system, u32(CAPTURE_START - start))
	if reason != .Budget || advance.state.clocks != CAPTURE_START {
		return false
	}
	buffer: [2 * machine.SAMPLE_CAPACITY]i16
	machine.read_audio(system, buffer[:])
	return machine.send_mail(system, ORIGIN)
}

trace :: proc(system: ^machine.Machine, run: ^Run) -> bool {
	if !start_capture(system) {
		return false
	}
	for clock: u32 = CAPTURE_START + 1; clock < LIMIT; clock += 1 {
		phase := cpu.Phase(cpu.cons32_cpu_observe(system.cpu_state, .Phase))
		bus: cpu.Machine_Bus_Report
		event := cpu.cons32_machine_step(system.cpu_state, &system.ram[0], &system.rom[0],
			                             system.ram_bytes, &system.devices[0], &bus)
		if event == .Idle || event == .Trapped {
			return false
		}
		run.active += u32(phase != .Interrupt_Wait)
		run.retired += u32(event == .Retired)
		if run.count == 0 && field(system, .Count) != 0 && !load_events(system, run) {
			return false
		}
		if run.next < run.count && run.events[run.next].target == clock {
			run.events[run.next].parked = phase == .Interrupt_Wait
		}
		observe_bus(run, bus, clock)
		if clock % 4096 == 0 || clock == run.until {
			capture(system, run)
		}
		if field(system, .Phase) == FAILED {
			return false
		}
		if clock == run.until {
			return field(system, .Phase) == DONE && run.next == run.count
		}
	}
	return false
}

verify :: proc(run: ^Run, policy: string) -> bool {
	if len(run.pcm) / 2 != int(u64(run.until) * 44100 / 16000000 -
	                         u64(CAPTURE_START) * 44100 / 16000000) ||
	   run.first_gate == 0 || run.first_gate >= run.events[0].target || run.unexpected != 0 {
		return false
	}
	run.min_delay = max(u32)
	for event in run.events[:run.count] {
		if event.ready < event.target || event.source == 0 {
			return false
		}
		delay := event.ready - event.target
		run.min_delay = min(run.min_delay, delay)
		run.max_delay = max(run.max_delay, delay)
		if event.source >= 2 {
			if delay > 3 {
				return false
			}
			run.seq_events += 1
		} else {
			run.cpu_events += 1
		}
	}
	if policy == "cpu" {
		return run.seq_events == 0 && run.list_reads == 0 && run.list_writes == 0
	}
	return run.list_writes == run.seq_events
}

write_pcm :: proc(path: string, pcm: []i16) -> (int, bool) {
	data := make([]u8, 2 * len(pcm))
	defer delete(data)
	audible := 0
	for i in 0 ..< len(pcm) / 2 {
		audible += int(pcm[2 * i] != 0 || pcm[2 * i + 1] != 0)
	}
	for sample, i in pcm {
		endian.put_u16(data[2 * i:][:2], .Little, u16(sample))
	}
	return audible, os.write_entire_file(path, data) == nil
}

experiment :: proc() -> bool {
	if len(os.args) != 6 {
		return false
	}
	effect, policy := os.args[3], os.args[4]
	if policy != "cpu" && policy != "seq" {
		return false
	}
	system: machine.Machine
	if !machine.init(&system) {
		return false
	}
	defer machine.destroy(&system)
	command := fmt.tprintf("run sidbench %s %s\n", effect, policy)
	if !boot(&system, os.args[1], os.args[2], command) {
		fmt.eprintfln("SID fixture failed during startup at guest line %d", field(&system, .Line))
		return false
	}
	run: Run
	defer delete(run.pcm)
	if !trace(&system, &run) || !verify(&run, policy) {
		fmt.eprintfln("SID fixture stopped in phase %d, line %d, %d/%d writes matched",
		              field(&system, .Phase), field(&system, .Line), run.next, run.count)
		if run.next < run.count {
			fmt.eprintfln("Next expected event %v", run.events[run.next])
		}
		return false
	}
	audible, saved := write_pcm(os.args[5], run.pcm[:])
	if !saved || audible == 0 {
		return false
	}
	fmt.printf("summary\t%s\t%s", effect, policy)
	values := [?]u32{
		u32(run.count), run.seq_events, run.cpu_events, run.min_delay, run.max_delay,
		run.until - CAPTURE_START, run.active, run.retired, field(&system, .Catalog),
		field(&system, .Setup), field(&system, .Initial_Service), field(&system, .Service),
		field(&system, .Calls), run.list_reads, run.list_writes, u32(len(run.pcm) / 2),
		u32(audible), run.first_gate,
	}
	for value in values {
		fmt.printf("\t%d", value)
	}
	fmt.println()
	for event, index in run.events[:run.count] {
		fmt.printfln("event\t%s\t%s\t%d\t%08x\t%08x\t%d\t%d\t%d\t%d\t%d", effect, policy, index + 1,
		            event.address, event.value, event.target, event.ready, event.ready - event.target,
		            event.source, int(event.parked))
	}
	return true
}

main :: proc() {
	if !experiment() {
		fmt.eprintln("Usage: cons32-sidbench KERNEL DISK EFFECT cpu|seq PCM_OUTPUT")
		os.exit(1)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
