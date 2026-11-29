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

// Advance the same C machine edge as a batch, with optional host observations afterward.
@(private)
clock_edge :: proc(machine: ^Machine, trace_bus: Bus_Trace) -> cpu.Event {
	bus: cpu.Machine_Bus_Report
	event := cpu.cons32_machine_step(
		machine.cpu_state, &machine.ram[0], &machine.rom[0], machine.ram_bytes, &machine.devices[0],
		&bus if trace_bus != nil else nil,
	)
	if event == .Idle {
		return event
	}
	if machine.profile.active {
		profile_edge(machine)
	}
	if machine.samples.active {
		sample_edge(machine)
	}
	if trace_bus != nil && bus.source == 1 {
		response := u64(bus.reply_high) << 32 | u64(bus.reply_low)
		ready := (response & cpu.BUS_READY) != 0
		trace_bus({
			clock = cpu.cons32_cpu_observe(machine.cpu_state, .Clocks),
			request = {bus.command, bus.address, bus.data, bus.lanes, bus.waited},
			ready = ready,
			failed = ready && (response & cpu.BUS_ERROR) != 0,
			refusal = u32((response >> cpu.BUS_REFUSAL_SHIFT) & cpu.BUS_REFUSAL_MASK),
			data = bus.reply_low,
		})
	}
	return event
}
