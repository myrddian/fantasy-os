package machine

import cpu "cons32:simulator/bindings"

@(private)
batch_edges :: proc(machine: ^Machine, limit: u32, stop_at_terminal := false) -> (u32, u32, cpu.Event) {
	if machine.samples.active {
		clocks, retired, event, _ := watched_edges(machine, limit, stop_at_terminal, false)
		return clocks, retired, event
	}
	clocks, retired: u32
	event := cpu.cons32_machine_run(
		machine.cpu_state, &machine.ram[0], &machine.rom[0], machine.ram_bytes, &machine.devices[0],
		limit, u32(stop_at_terminal), &clocks, &retired,
	)
	return clocks, retired, event
}

// One clock edge: the interrupt level, the bus access, the CPU tick and the device tick. An Idle
// event means the CPU did not advance, and the devices did not tick either.
@(private)
clock_edge :: proc(machine: ^Machine, trace_bus: Bus_Trace) -> cpu.Event {
	// The level computed after the previous edge's device tick reaches the CPU before this
	// edge, ahead of this edge's bus access, which only affects the level of the next edge.
	cpu.cons32_cpu_set_irq(machine.cpu_state, cpu.cons32_devices_irq(&machine.devices[0]))
	request := bus_request(machine)
	response: u64
	if request.command != .Idle && cpu.GFX_BASE <= request.address && request.address < cpu.GFX_END {
		response = cpu.cons32_video_bus_profile(
			&machine.devices[0], request.command, request.address, request.data, request.lanes, request.waited,
			observe(machine.cpu_state, .Bus_Profile),
		)
	} else if request.command != .Idle && cpu.MMIO_BASE <= request.address && request.address < cpu.MMIO_END {
		response = cpu.cons32_devices_bus_profile(
			&machine.devices[0], request.command, request.address, request.data, request.lanes,
			observe(machine.cpu_state, .Bus_Profile),
		)
	} else if request.command != .Idle {
		response = cpu.cons32_memory_cycle(
			&machine.ram[0], &machine.rom[0], machine.ram_bytes, request.command, request.address,
			request.data, request.lanes, request.waited,
		)
	}
	event := cpu.cons32_cpu_tick_bus(machine.cpu_state, response)
	if event == .Idle {
		return event
	}
	if machine.profile.active {
		profile_edge(machine)
	}
	if machine.samples.active {
		sample_edge(machine)
	}
	cpu.cons32_devices_tick(&machine.devices[0])
	if request.command != .Idle && trace_bus != nil {
		trace_bus({
			clock = cpu.cons32_cpu_observe(machine.cpu_state, .Clocks),
			request = request,
			ready = (response & cpu.BUS_READY) != 0,
			failed = (response & cpu.BUS_ERROR) != 0,
			refusal = u32((response >> cpu.BUS_REFUSAL_SHIFT) & cpu.BUS_REFUSAL_MASK),
			data = u32(response),
		})
	}
	return event
}
