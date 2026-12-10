/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "base:runtime"
import "core:mem"
import "cons32:microcode"
import "cons32:native"
import cpu "cons32:simulator/bindings"

MAX_CLOCKS :: 4096
MAX_CLOCKS_PER_MICROINSTRUCTION :: 256

Machine :: struct {
	cpu_state: rawptr,
	ram:       []byte,
	rom:       []byte,
	devices:   []byte,
	allocator: runtime.Allocator,
	// The RAM size in bytes, len(ram), fixed for the machine's life (ram_size.odin).
	ram_bytes: u32,
	// The graphics selection and sizes given to init (config.odin), fixed for the machine's life.
	config:    Machine_Config,
	// Debugger state (debug.odin). Not part of the machine: reset and snapshots leave it alone.
	breakpoints: Breakpoints,
	// Native dispatch observations for the current CPU run, outside saved machine state.
	profile: Native_Profile,
	// The sampled profile (profile_sample.odin), outside saved machine state like profile.
	samples: Sample_Profile,
	// Optional CLI hotspot sampler, owned by this host and excluded from snapshots.
	hotspot: ^Hotspot_Profile,
	// The native decoder version for the debugger. Both native and raw control loads use v6.
	version:     int,
	// The kernel object's symbols loaded with --symbols (kernel_object.odin), empty without one.
	// Reset and snapshots leave them alone.
	kernel_object: Kernel_Object,
	disk_session: Disk_Session,
	workspace_upload: Workspace_Upload,
}

Bus_Request :: struct {
	command: cpu.Bus_Command,
	address: u32,
	data:    u32,
	lanes:   u32,
	waited:  u32,
}

// The last bus request with the contract and refresh signals, in one flat JSON object.
Bus_Report :: struct {
	command:                            cpu.Bus_Command,
	address, data, lanes, waited:       u32,
	contract, refresh_age:              u32,
	refresh_edges, refresh_stall_edges: u64,
}

Bus_Edge :: struct {
	clock:   u64,
	request: Bus_Request,
	ready:   bool,
	failed:  bool,
	refusal: u32,
	data:    u32,
}

Bus_Trace :: #type proc(edge: Bus_Edge)

Native_State :: struct {
	npc, ir, dsp, rsp, tos, nos: u32,
	buffered, prefetched:        u32,
	mode:                        bool,
	dispatches:                  u64,
	ds_limit, ds_base:           u32,
	rs_limit, rs_base:           u32,
	fault_address, ir_address:   u32,
	fault_pc, length, operand:   u32,
	operand_valid:               bool,
	fault_vector:                bool,
	fault_count, fault_first:   u32,
	fault_kind, fault_control:  u32,
	fault_reply, fault_cause:    u32,
	clock_high_latch:           u32,
	bus_profile:                 u32,
	ie:                          bool,
}

State :: struct {
	micro_pc:       u32,
	phase:          cpu.Phase,
	clocks:         u64,
	fault:          cpu.Fault,
	flags:          u32,
	instruction:    u64,
	a_operand:      u32,
	m_operand:      u32,
	a:              [cpu.SCRATCH_WORDS]u32,
	m:              [cpu.SCRATCH_WORDS]u32,
	dispatch_index: u32,
	return_depth:   u32,
	bus:            Bus_Report,
	native:         Native_State,
}

// A vblank run may advance more than 2^32 edges in one call.
Run_Result :: struct {
	clocks:  u64,
	retired: u64,
	state:   State,
}

// Creates a machine with ram_bytes of RAM, a size that ram_size_valid accepts, and the given
// configuration, V1 unless one is given. It follows the order of creation of ABI v22: the CPU is
// reset and given the configuration's bus contract, and the device array is sized by the
// configuration, zeroed, configured and reset. False, with nothing left allocated, on failure.
init :: proc(
	machine: ^Machine,
	allocator := context.allocator,
	ram_bytes: u32 = cpu.RAM_BYTES,
	config := V1_CONFIG,
) -> bool {
	if cpu.cons32_cpu_abi_version() != cpu.ABI_VERSION || !ram_size_valid(ram_bytes) {
		return false
	}
	device_bytes := config_device_bytes(config)
	if device_bytes == 0 {
		return false
	}
	machine^ = {allocator = allocator, ram_bytes = ram_bytes, config = config}
	if !create_cpu(machine) || !create_devices(machine, device_bytes) || !reset(machine) {
		destroy(machine)
		return false
	}
	return true
}

// Allocates the CPU, RAM and ROM, then resets the CPU and sets its bus contract.
@(private = "file")
create_cpu :: proc(machine: ^Machine) -> bool {
	allocator := machine.allocator
	state, err := mem.alloc(int(cpu.cons32_cpu_size()), int(cpu.cons32_cpu_alignment()), allocator)
	if err != nil {
		return false
	}
	machine.cpu_state = state
	ram_error, rom_error: runtime.Allocator_Error
	machine.ram, ram_error = make([]byte, int(machine.ram_bytes), allocator)
	machine.rom, rom_error = make([]byte, cpu.ROM_BYTES, allocator)
	if ram_error != nil || rom_error != nil {
		return false
	}
	cpu.cons32_cpu_reset(state)
	return cpu.cons32_cpu_configure(state, config_bus_contract(machine.config)) == 1
}

// Allocates zeroed device storage of the configuration's size, writes the configuration into it
// once and resets it.
@(private = "file")
create_devices :: proc(machine: ^Machine, device_bytes: int) -> bool {
	devices, err := make([]byte, device_bytes, machine.allocator)
	if err != nil {
		return false
	}
	machine.devices = devices
	config := machine.config
	configured := cpu.cons32_devices_configure(
		&devices[0],
		u32(device_bytes),
		config.graphics,
		config.tram_input,
		config.tram_map,
		config.tram_output,
		config.vram,
	)
	if int(configured) != device_bytes {
		return false
	}
	cpu.cons32_devices_reset(&devices[0], machine.ram_bytes)
	return true
}

destroy :: proc(machine: ^Machine) {
	unmount_disk_file(machine)
	destroy_kernel_object(&machine.kernel_object, machine.allocator)
	delete(machine.devices, machine.allocator)
	delete(machine.rom, machine.allocator)
	delete(machine.ram, machine.allocator)
	if machine.hotspot != nil {
		mem.free(machine.hotspot, machine.allocator)
	}
	mem.free(machine.cpu_state, machine.allocator)
	machine^ = {}
}

// Resets the CPU and devices. The configuration and the bus contract are kept.
reset :: proc(machine: ^Machine) -> bool {
	machine.workspace_upload.active = false
	program := boot_program()
	if !load_program(machine, &program) {
		return false
	}
	cpu.cons32_devices_reset(&machine.devices[0], machine.ram_bytes)
	return true
}

load_rom :: proc(machine: ^Machine, image: []byte) -> bool {
	if len(image) > len(machine.rom) || bus_request(machine).command != .Idle ||
	   cpu.cons32_machine_bus_request(machine.cpu_state, nil) != .Idle {
		return false
	}
	copy(machine.rom, image)
	mem.zero_slice(machine.rom[len(image):])
	return true
}

load_program :: proc(machine: ^Machine, program: ^microcode.Program) -> bool {
	if cpu.cons32_cpu_load_program(machine.cpu_state, &program.control[0], &program.dispatch[0]) == 0 {
		return false
	}
	cpu.cons32_machine_seq_reset(machine.cpu_state, &machine.devices[0])
	profile_clear(machine)
	hotspot_restart(machine)
	machine.version = native.VERSION_V6
	return true
}

clock_count :: proc(machine: ^Machine) -> u64 {
	return cpu.cons32_cpu_observe(machine.cpu_state, .Clocks)
}

inspect :: proc(machine: ^Machine) -> State {
	state := machine.cpu_state
	result := State{
		micro_pc = u32(cpu.cons32_cpu_observe(state, .Micro_PC)),
		phase = cpu.Phase(cpu.cons32_cpu_observe(state, .Phase)),
		clocks = clock_count(machine),
		fault = cpu.Fault(cpu.cons32_cpu_observe(state, .Fault)),
		flags = u32(cpu.cons32_cpu_observe(state, .Flags)),
		instruction = cpu.cons32_cpu_observe(state, .Instruction),
		a_operand = u32(cpu.cons32_cpu_observe(state, .A_Operand)),
		m_operand = u32(cpu.cons32_cpu_observe(state, .M_Operand)),
		dispatch_index = u32(cpu.cons32_cpu_observe(state, .Dispatch_Index)),
		return_depth = u32(cpu.cons32_cpu_observe(state, .Return_Depth)),
		bus = bus_report(machine),
		native = {
			npc = observe(state, .NPC),
			ir = observe(state, .IR),
			dsp = observe(state, .DSP),
			rsp = observe(state, .RSP),
			tos = observe(state, .TOS),
			nos = observe(state, .NOS),
			buffered = observe(state, .Buffered),
			prefetched = observe(state, .Prefetched),
			mode = cpu.cons32_cpu_observe(state, .Native_Mode) != 0,
			dispatches = cpu.cons32_cpu_observe(state, .Native_Count),
			ds_limit = observe(state, .DS_Limit),
			ds_base = observe(state, .DS_Base),
			rs_limit = observe(state, .RS_Limit),
			rs_base = observe(state, .RS_Base),
			fault_address = observe(state, .Fault_Address),
			fault_count = observe(state, .Fault_Count),
			fault_first = observe(state, .Fault_First),
			fault_kind = observe(state, .Fault_Kind),
			fault_control = observe(state, .Fault_Control),
			fault_reply = observe(state, .Fault_Reply),
			fault_cause = observe(state, .Fault_Cause),
			clock_high_latch = observe(state, .Clock_High_Latch),
			bus_profile = observe(state, .Bus_Profile),
			ir_address = observe(state, .IR_Address),
			fault_pc = observe(state, .Fault_PC),
			length = observe(state, .Native_Length),
			operand = observe(state, .Native_Operand),
			operand_valid = observe(state, .Native_Operand_Valid) != 0,
			fault_vector = cpu.cons32_cpu_observe(state, .Fault_Vector) != 0,
			ie = cpu.cons32_cpu_observe(state, .IE) != 0,
		},
	}
	for index in 0..<cpu.SCRATCH_WORDS {
		result.a[index] = cpu.cons32_cpu_read_scratch(state, .A, u32(index))
		result.m[index] = cpu.cons32_cpu_read_scratch(state, .M, u32(index))
	}
	return result
}

@(private)
observe :: proc(state: rawptr, signal: cpu.Signal) -> u32 {
	return u32(cpu.cons32_cpu_observe(state, signal))
}

// Fills the caller's buffer with count words of a scratchpad bank starting at start. It fails
// for a count of zero or above 64, a range outside the bank or a buffer that is too small.
read_scratch :: proc(
	machine: ^Machine,
	bank: cpu.Bank,
	start, count: u32,
	buffer: []u32,
) -> ([]u32, bool) {
	size := u32(cpu.A_WORDS) if bank == .A else u32(cpu.M_WORDS)
	if count == 0 || count > 64 || start > size || count > size - start || len(buffer) < int(count) {
		return nil, false
	}
	for index in 0..<count {
		buffer[index] = cpu.cons32_cpu_read_scratch(machine.cpu_state, bank, start + index)
	}
	return buffer[:count], true
}

run_clocks :: proc(machine: ^Machine, clocks: u32) -> (Run_Result, bool) {
	if clocks == 0 || clocks > MAX_CLOCKS {
		return {}, false
	}
	return run(machine, clocks, false), true
}

step_micro :: proc(
	machine: ^Machine,
	limit: u32 = MAX_CLOCKS_PER_MICROINSTRUCTION,
	trace_bus: Bus_Trace = nil,
) -> Run_Result {
	return run(machine, min(limit, MAX_CLOCKS_PER_MICROINSTRUCTION), true, trace_bus)
}

@(private)
bus_request :: proc(machine: ^Machine) -> Bus_Request {
	request: Bus_Request
	request.command = cpu.cons32_cpu_bus_request(
		machine.cpu_state, &request.address, &request.data, &request.lanes, &request.waited,
	)
	return request
}

@(private = "file")
bus_report :: proc(machine: ^Machine) -> Bus_Report {
	request, signals := bus_request(machine), bus_signals(machine)
	return {
		command = request.command, address = request.address, data = request.data,
		lanes = request.lanes, waited = request.waited,
		contract = signals.contract, refresh_age = signals.refresh_age,
		refresh_edges = signals.refresh_edges, refresh_stall_edges = signals.refresh_stall_edges,
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
