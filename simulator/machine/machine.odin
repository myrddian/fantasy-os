package machine

import "base:runtime"
import "core:mem"
import "cons32:microcode"
import cpu "cons32:simulator/bindings"

MAX_CLOCKS :: 4096
MAX_CLOCKS_PER_MICROINSTRUCTION :: 6

Machine :: struct {
	cpu_state: rawptr,
	ram:       []byte,
	rom:       []byte,
	devices:   []byte,
	allocator: runtime.Allocator,
}

Bus_Request :: struct {
	command: cpu.Bus_Command,
	address: u32,
	data:    u32,
	lanes:   u32,
	waited:  u32,
}

Bus_Edge :: struct {
	clock:   u64,
	request: Bus_Request,
	ready:   bool,
	failed:  bool,
	data:    u32,
}

Bus_Trace :: #type proc(edge: Bus_Edge)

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
	bus:            Bus_Request,
}

Run_Result :: struct {
	clocks:  u32,
	retired: u32,
	state:   State,
}

init :: proc(machine: ^Machine, allocator := context.allocator) -> bool {
	if cpu.cons32_cpu_abi_version() != cpu.ABI_VERSION {
		return false
	}
	state, err := mem.alloc(int(cpu.cons32_cpu_size()), int(cpu.cons32_cpu_alignment()), allocator)
	if err != nil {
		return false
	}
	ram, ram_error := make([]byte, cpu.RAM_BYTES, allocator)
	if ram_error != nil {
		mem.free(state, allocator)
		return false
	}
	rom, rom_error := make([]byte, cpu.ROM_BYTES, allocator)
	if rom_error != nil {
		delete(ram, allocator)
		mem.free(state, allocator)
		return false
	}
	devices, device_error := make([]byte, cpu.DEVICE_BYTES, allocator)
	if device_error != nil {
		delete(rom, allocator)
		delete(ram, allocator)
		mem.free(state, allocator)
		return false
	}
	machine^ = {state, ram, rom, devices, allocator}
	if !reset(machine) {
		destroy(machine)
		return false
	}
	return true
}

destroy :: proc(machine: ^Machine) {
	delete(machine.devices, machine.allocator)
	delete(machine.rom, machine.allocator)
	delete(machine.ram, machine.allocator)
	mem.free(machine.cpu_state, machine.allocator)
	machine^ = {}
}

reset :: proc(machine: ^Machine) -> bool {
	program := boot_program()
	if !load_program(machine, &program) {
		return false
	}
	cpu.cons32_devices_reset(&machine.devices[0])
	return true
}

load_rom :: proc(machine: ^Machine, image: []byte) -> bool {
	if len(image) > len(machine.rom) || bus_request(machine).command != .Idle {
		return false
	}
	copy(machine.rom, image)
	mem.zero_slice(machine.rom[len(image):])
	return true
}

load_program :: proc(machine: ^Machine, program: ^microcode.Program) -> bool {
	return cpu.cons32_cpu_load_program(
		machine.cpu_state,
		&program.control[0],
		&program.dispatch[0],
	) != 0
}

inspect :: proc(machine: ^Machine) -> State {
	state := machine.cpu_state
	result := State{
		micro_pc = u32(cpu.cons32_cpu_observe(state, .Micro_PC)),
		phase = cpu.Phase(cpu.cons32_cpu_observe(state, .Phase)),
		clocks = cpu.cons32_cpu_observe(state, .Clocks),
		fault = cpu.Fault(cpu.cons32_cpu_observe(state, .Fault)),
		flags = u32(cpu.cons32_cpu_observe(state, .Flags)),
		instruction = cpu.cons32_cpu_observe(state, .Instruction),
		a_operand = u32(cpu.cons32_cpu_observe(state, .A_Operand)),
		m_operand = u32(cpu.cons32_cpu_observe(state, .M_Operand)),
		dispatch_index = u32(cpu.cons32_cpu_observe(state, .Dispatch_Index)),
		return_depth = u32(cpu.cons32_cpu_observe(state, .Return_Depth)),
		bus = bus_request(machine),
	}
	for index in 0..<cpu.SCRATCH_WORDS {
		result.a[index] = cpu.cons32_cpu_read_scratch(state, .A, u32(index))
		result.m[index] = cpu.cons32_cpu_read_scratch(state, .M, u32(index))
	}
	return result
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

@(private)
run :: proc(machine: ^Machine, limit: u32, stop_on_retire: bool, trace_bus: Bus_Trace = nil) -> Run_Result {
	result: Run_Result
	for result.clocks < limit {
		request := bus_request(machine)
		response: u64
		if request.command != .Idle && request.address >= cpu.MMIO_BASE && request.address < cpu.MMIO_END {
			response = cpu.cons32_devices_bus(
				&machine.devices[0], request.command, request.address, request.data, request.lanes,
			)
		} else if request.command != .Idle {
			response = cpu.cons32_memory_cycle(
				&machine.ram[0], &machine.rom[0], request.command, request.address, request.data,
				request.lanes, request.waited,
			)
		}
		event := cpu.cons32_cpu_tick_bus(machine.cpu_state, response)
		if event == .Idle {
			break
		}
		cpu.cons32_devices_tick(&machine.devices[0])
		result.clocks += 1
		if request.command != .Idle && trace_bus != nil {
			trace_bus({
				clock = cpu.cons32_cpu_observe(machine.cpu_state, .Clocks),
				request = request,
				ready = (response & cpu.BUS_READY) != 0,
				failed = (response & cpu.BUS_ERROR) != 0,
				data = u32(response),
			})
		}
		if event == .Retired {
			result.retired += 1
			if stop_on_retire {
				break
			}
		}
		if event == .Trapped {
			break
		}
	}
	result.state = inspect(machine)
	return result
}
