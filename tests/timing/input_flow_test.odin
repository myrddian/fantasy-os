package timing

import "core:encoding/endian"
import "core:testing"

import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// The input FIFO's resume points (tests/kernel/input_flow/main.c, precheck I3): this host pushes
// twelve character events whenever the guest asks, and checks that phase B's are all queued by
// the time the next tick starts, which only the idle task's resume brings about.
FLOW_IMAGE :: #load("../../build/kernel-input-flow-test.c32n", []byte)
FLOW_PHASE :: 0x1100
FLOW_REQUEST :: 0x1104
FLOW_COUNT_ADDRESS :: 0x1110
FLOW_TAG :: 0x1a5e_0000
FLOW_EVENTS :: 12
FLOW_TICKS :: 0x1000 + 4 * 9 // the info block's tick count
FLOW_EDGES :: u64(400_000_000)

ram_word :: proc(system: ^machine.Machine, address: u32) -> u32 {
	value, _ := endian.get_u32(system.ram[address:][:4], .Little)
	return value
}

@(test)
input_flow_resume_points :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !testing.expect(t, machine.load_native(&system, FLOW_IMAGE)) {
		return
	}
	state := system.cpu_state
	watching := false
	watched_ticks: u32
	at_tick := -1
	event: cpu.Event
	for edges: u64 = 0; edges < FLOW_EDGES; {
		clocks, retired: u32
		event = cpu.cons32_machine_run(
			state, &system.ram[0], &system.rom[0], system.ram_bytes, &system.devices[0], 1, 0,
			&clocks, &retired,
		)
		edges += u64(clocks)
		if event == .Idle || event == .Trapped {
			break
		}
		if watching && ram_word(&system, FLOW_TICKS) != watched_ticks {
			at_tick = int(ram_word(&system, ram_word(&system, FLOW_COUNT_ADDRESS)))
			watching = false
		}
		request := ram_word(&system, FLOW_REQUEST)
		if request != FLOW_TAG | FLOW_EVENTS {
			continue
		}
		for i in u32(0) ..< FLOW_EVENTS {
			machine.push_input(&system, machine.CHARACTER_EVENT | ('a' + i))
		}
		endian.put_u32(system.ram[FLOW_REQUEST:][:4], .Little, 0)
		if ram_word(&system, FLOW_PHASE) == 2 {
			watching, watched_ticks = true, ram_word(&system, FLOW_TICKS)
		}
	}
	testing.expectf(t, cpu.cons32_cpu_observe(state, .TOS) == PASS, "the guest stopped with %x",
	                cpu.cons32_cpu_observe(state, .TOS))
	testing.expect_value(t, at_tick, FLOW_EVENTS)
}
