package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

@(private)
scalar_budget :: proc(machine: ^Machine, limit: u32) -> Run_Result {
	result: Run_Result
	for _ in 0..<limit {
		event := clock_edge(machine, nil)
		if event == .Idle {
			break
		}
		result.clocks += 1
		if event == .Retired {
			result.retired += 1
		}
		if event == .Trapped {
			break
		}
	}
	result.state = inspect(machine)
	return result
}

@(test)
batched_clock_matches_scalar_io_and_deadlines :: proc(t: ^testing.T) {
	DISK_COMMAND :: 0xf0054208
	scalar, batched: Machine
	if !testing.expect(t, init(&scalar)) {
		return
	}
	defer destroy(&scalar)
	if !testing.expect(t, init(&batched)) {
		return
	}
	defer destroy(&batched)

	builder: Builder
	mark(&builder, "poll")
	for address in ([?]u32{cpu.VIDEO_BASE + 8, 0xf005b120, 0xf0200000, TIMER0_PERIOD + 4}) {
		lit(&builder, address)
		op(&builder, .LOAD, .DROP)
	}
	// ACK while key and mail levels remain asserted, then leave a quiet span between polls.
	lit(&builder, 0x14)
	lit(&builder, IRQ_ENABLE + 4)
	op(&builder, .STORE)
	lit(&builder, 211)
	mark(&builder, "delay")
	lit(&builder, 1)
	op(&builder, .SUB, .DUP)
	branch(&builder, .JZ, "done")
	branch(&builder, .JMP, "delay")
	mark(&builder, "done")
	op(&builder, .DROP)
	branch(&builder, .JMP, "poll")
	image := finish(&builder)
	defer delete(image)
	for system in ([?]^Machine{&scalar, &batched}) {
		if !testing.expect(t, load_native(system, image)) {
			return
		}
		devices := &system.devices[0]
		for write in ([?][2]u32{
			{IRQ_ENABLE, 0x7f}, {TIMER0_PERIOD, 362}, {DISK_COMMAND, 1}, {cpu.VIDEO_BASE + 4, 1},
		}) {
			testing.expect_value(t, cpu.cons32_devices_bus(devices, .Write, write[0], write[1], 15), cpu.BUS_READY)
		}
		testing.expect_value(t, cpu.cons32_input_push(devices, 0x07000061), 1)
		testing.expect_value(t, cpu.cons32_mail_send(devices, 123), 1)
	}

	for budget in ([?]u32{0, 1, 361, 1, 32, 4096, 262_166, 256, 533_400}) {
		expected := scalar_budget(&scalar, budget)
		actual := run(&batched, budget, false)
		testing.expect_value(t, actual, expected)
	}
	scalar_cpu, batched_cpu: [cpu.CPU_SNAPSHOT_WORDS]u64
	cpu.cons32_cpu_save(scalar.cpu_state, &scalar_cpu[0])
	cpu.cons32_cpu_save(batched.cpu_state, &batched_cpu[0])
	testing.expect(t, scalar_cpu == batched_cpu)
	testing.expect(t, string(scalar.ram) == string(batched.ram))
	testing.expect(t, string(scalar.devices) == string(batched.devices))
}

@(test)
batched_terminal_stop_preserves_the_last_irq_sample :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	halt := run(&system, 9, false)
	testing.expect_value(t, halt.state.phase, cpu.Phase.Halted)
	devices := &system.devices[0]
	reply := cpu.cons32_devices_bus(devices, .Write, IRQ_ENABLE, 0x10, 15)
	testing.expect_value(t, reply, cpu.BUS_READY)
	testing.expect_value(t, cpu.cons32_mail_send(devices, 123), 1)
	cpu.cons32_devices_tick(devices)
	testing.expect_value(t, cpu.cons32_devices_irq(devices), 1)
	testing.expect_value(t, observe(system.cpu_state, .IRQ), 0)

	clocks, retired, stopped := batch_edges(&system, 1, true)
	testing.expect(t, clocks == 0 && retired == 0 && stopped == .Idle)
	testing.expect_value(t, observe(system.cpu_state, .IRQ), 0)
	clocks, retired, stopped = batch_edges(&system, 1)
	testing.expect(t, clocks == 0 && retired == 0 && stopped == .Idle)
	testing.expect_value(t, observe(system.cpu_state, .IRQ), 1)
}
