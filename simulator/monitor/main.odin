/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package monitor

import "core:fmt"
import "core:os"
import "cons32:microcode"
import "cons32:native"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

main :: proc() {
	options, err := parse_options(os.args[1:])
	if err != "" {
		fmt.eprintln(err)
		if err != "Image path must be non-empty" {
			fmt.eprintln("Usage: cons32-monitor [--clocks N | --max-clocks N | --vblanks N] [--trace-micro] [--ram-mib N]")
			fmt.eprintln("       [--sequencer-state] [PROGRAM.c32u | --native PROGRAM.c32n | --restore FILE]")
			fmt.eprintln("       [--rom FILE] [--save FILE] [--disk FILE] [--disk-out FILE | --disk-volatile] [--frame FILE]")
			fmt.eprintln("      ", machine.CONFIG_USAGE)
			fmt.eprintln("       [--gfx-timeline FILE] [--gfx-timeline-event N --gfx-timeline-detail FILE]  (Graphics V2)")
			fmt.eprintln("       [--wav FILE] [--text FILE] [--profile FILE] [--hotspots FILE] [--symbols KERNEL.o]")
		}
		os.exit(2)
	}
	if !run_program(options) {
		os.exit(1)
	}
}

run_program :: proc(options: Options) -> bool {
	system: machine.Machine
	config, config_ok := machine_config(options)
	if !config_ok {
		return false
	}
	if !machine.init(&system, ram_bytes = options.ram_bytes, config = config) {
		fmt.eprintln("Could not initialize the CONS-32 machine")
		return false
	}
	defer machine.destroy(&system)

	if !load_run(&system, options) || !start_profiles(&system, options) {
		return false
	}
	audio: [dynamic]byte
	defer delete(audio)
	if options.wav != "" {
		if resize(&audio, WAV_HEADER_BYTES) != nil {
			fmt.eprintln("Could not allocate an audio export buffer")
			return false
		}
		// Keep any queued frames supplied by a restored snapshot.
		if !capture_audio(&system, &audio) {
			return false
		}
	}

	state: machine.State
	ok: bool
	switch {
	case options.vblanks != 0:
		state, ok = run_video(&system, options.vblanks, &audio)
	case options.max_clocks != 0:
		state, ok = run_budget(&system, options.max_clocks, &audio)
	case:
		state = run_traced(&system, options)
		ok = capture_audio(&system, &audio)
	}
	hotspots_ok := options.hotspots == "" || machine.write_hotspots(&system, options.hotspots)
	if !ok {
		return false
	}
	if options.profile != "" && !write_profile(&system, options.profile) {
		return false
	}
	print_state(&system, state, options.native_program != "")
	if options.sequencer_state {
		print_sequencer(&system)
	}
	if options.vblanks != 0 {
		print_video(&system)
	}
	if options.save != "" && !save_file(&system, options.save) {
		return false
	}
	disk_ok := machine.close_disk_session(&system)
	exported := export_devices(&system, options, audio[:]) && gfx_timeline_export(&system, options)
	return exported && disk_ok && run_succeeded(options, state) && hotspots_ok
}

// The configuration to create: the options', or on a restore without --graphics the file's.
machine_config :: proc(options: Options) -> (machine.Machine_Config, bool) {
	if options.restore != "" && !options.config_explicit {
		return restore_config(options.restore)
	}
	return options.config, true
}

load_run :: proc(system: ^machine.Machine, options: Options) -> bool {
	if options.symbols != "" && machine.load_kernel_object(system, options.symbols) != .None {
		return false
	}
	if options.rom != "" && !load_rom_file(system, options.rom) {
		return false
	}
	if options.disk != "" && !machine.mount_disk_file(system, options.disk, options.disk_out, options.volatile_disk) {
		return false
	}
	switch {
	case options.restore != "":
		if !restore_file(system, options.restore) {
			return false
		}
		fmt.printfln("CONS-32 snapshot %s", options.restore)
	case options.program != "":
		if !load_image(system, options.program) {
			return false
		}
		fmt.printfln("CONS-32 microprogram %s", options.program)
	case options.native_program != "":
		if !load_native_file(system, options.native_program) {
			return false
		}
		fmt.printfln("CONS-32 native program %s", options.native_program)
	case:
		fmt.println("CONS-32 boot microprogram")
	}
	return true
}

run_traced :: proc(system: ^machine.Machine, options: Options) -> machine.State {
	before := machine.inspect(system)
	remaining := options.clocks
	is_native := options.native_program != ""
	show_micro := !is_native || options.trace_micro
	bus_trace := trace_bus if show_micro else nil
	for remaining > 0 && before.phase != .Halted && before.phase != .Faulted {
		// One edge at a time, so the MIR before the edge is the word that retires on it.
		result := machine.step_micro(system, 1, bus_trace)
		after := result.state
		remaining -= u32(result.clocks)
		if is_native && after.native.dispatches != before.native.dispatches {
			address := u32(cpu.cons32_cpu_observe(system.cpu_state, .IR_Address))
			fmt.printfln("clock %02d  PC %08X  %v", after.clocks, address, native.Opcode(after.native.ir))
		}
		if result.retired != 0 && show_micro {
			trace(system, before, after)
		}
		before = after
	}
	return before
}

print_state :: proc(system: ^machine.Machine, state: machine.State, is_native: bool) {
	fmt.printfln("%v at uPC=%03X after %d clocks   A0=%d A1=%d A2=%d M0=%d M1=%d",
		state.phase, state.micro_pc, state.clocks,
		state.a[0], state.a[1], state.a[2], state.m[0], state.m[1])
	if is_native {
		print_native_state(system, state)
	}
}

run_succeeded :: proc(options: Options, state: machine.State) -> bool {
	if state.fault != .None {
		if state.fault == .Micro_Trap {
			fmt.eprintfln("CPU fault: Micro_Trap reason %d", (state.instruction >> 45) & 255)
		} else {
			fmt.eprintfln("CPU fault: %v", state.fault)
		}
		return false
	}
	if state.phase == .Halted {
		return options.native_program != "" || options.program != "" || options.restore != "" || state.a[2] == 3
	}
	if options.max_clocks != 0 {
		fmt.eprintfln("Clock budget exhausted after %d clocks", state.clocks)
		return false
	}
	if !options.explicit_clocks && options.vblanks == 0 {
		fmt.eprintln("Microprogram clock budget exhausted")
		return false
	}
	return true
}

// Runs without tracing and drains audio well before the ring can fill.
run_budget :: proc(system: ^machine.Machine, budget: u32, audio: ^[dynamic]byte) -> (machine.State, bool) {
	remaining := budget
	state := machine.inspect(system)
	for remaining > 0 && state.phase != .Halted && state.phase != .Faulted {
		result, _ := machine.run_clocks(system, min(remaining, machine.MAX_CLOCKS))
		state = result.state
		if !capture_audio(system, audio) {
			return state, false
		}
		if result.clocks == 0 {
			break
		}
		remaining -= u32(result.clocks)
	}
	return state, true
}

print_native_state :: proc(system: ^machine.Machine, state: machine.State) {
	native_state := state.native
	fmt.printf("PC=%08X SP=%08X RP=%08X HP=%08X", native_state.npc, native_state.dsp,
		native_state.rsp, state.a[3])
	if top, ok := machine.native_tos(system); ok {
		fmt.printf(" TOS=%08X", top)
	}
	fmt.println()
}

trace_bus :: proc(edge: machine.Bus_Edge) {
	request := edge.request
	fmt.printf("clock %02d  BUS %v [%08X] lanes=%X", edge.clock,
		request.command, request.address, request.lanes)
	if request.command == .Write {
		fmt.printf(" data=%08X", request.data)
	}
	switch {
	case edge.failed:
		fmt.println(" ERROR")
	case edge.refusal != 0:
		fmt.printfln(" REFUSED reason=%d data=%08X", edge.refusal, edge.data)
	case !edge.ready:
		fmt.println(" WAIT")
	case request.command == .Read:
		fmt.printfln(" READY data=%08X", edge.data)
	case:
		fmt.println(" READY")
	}
}

load_image :: proc(system: ^machine.Machine, path: string) -> bool {
	data: [microcode.IMAGE_SIZE + 1]byte
	count, ok := machine.read_host_file(path, data[:])
	if !ok {
		return false
	}
	if count != microcode.IMAGE_SIZE || string(data[:len(microcode.IMAGE_HEADER)]) != microcode.IMAGE_HEADER {
		fmt.eprintfln("%s: invalid CONS-32 image size or header", path)
		return false
	}
	program, parsed := microcode.read_image(data[:count])
	if !parsed || !machine.load_program(system, &program) {
		fmt.eprintfln("%s: invalid control word or dispatch entry", path)
		return false
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
