package machine

import "core:testing"
import "cons32:microcode"
import cpu "cons32:simulator/bindings"

// The snapshot keeps the interrupt-line replay behavior introduced by v4.

@(private)
store_word :: proc(b: ^Builder, value, address: u32) {
	lit(b, value)
	lit(b, address)
	op(b, .STORE)
}

// Timer 0 raises the interrupt while the main loop counts on the data stack. The handler
// disables the source and counts the entry in RAM, which ends the loop.
@(private = "file")
counting_program :: proc() -> []byte {
	b: Builder
	branch(&b, .LIT, "handler")
	op(&b, .SETIVEC)
	store_word(&b, 50, TIMER0_PERIOD)
	store_word(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	lit(&b, 0)
	mark(&b, "loop")
	lit(&b, 1)
	op(&b, .ADD)
	lit(&b, COUNTER)
	op(&b, .LOAD)
	lit(&b, 1)
	op(&b, .EQ)
	branch(&b, .JZ, "loop")
	op(&b, .HALT)
	mark(&b, "handler")
	store_word(&b, 0, IRQ_ENABLE)
	lit(&b, 1)
	lit(&b, COUNTER)
	op(&b, .STORE)
	op(&b, .IRET)

	return finish(&b)
}

// A snapshot taken at every edge from the IRQ rising until vector 6 has pushed its return
// address restores to a machine that completes identically. The restored machine needs no
// set_irq call: the run loop re-derives the level and the CPU restores its sample.
@(test)
snapshot_mid_irq_replays :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	image := counting_program()
	defer delete(image)
	if !testing.expect(t, load_native(&system, image)) {
		return
	}
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)

	// The v2 return stack is empty at 01000000, and vector 6 pushes the interrupted NPC.
	EMPTY_RSP :: 0x01000000
	snapshots := 0
	for edge in 0 ..< 3000 {
		result, _ := run_clocks(&system, 1)
		state := result.state
		if cpu.cons32_cpu_observe(system.cpu_state, .IRQ) == 0 && snapshots == 0 {
			continue
		}
		testing.expect(t, save_snapshot(&system, snapshot))
		testing.expect(t, restore_snapshot(&fork, snapshot))
		testing.expectf(t, inspect(&fork) == state, "edge %d restores differently", edge)
		expected, _ := run_clocks(&system, 600)
		actual, _ := run_clocks(&fork, 600)
		testing.expectf(t, expected == actual, "edge %d completes differently", edge)
		expect_ram(t, &fork, COUNTER, {1})
		// Return the source machine to the snapshot edge and step on from there.
		testing.expect(t, restore_snapshot(&system, snapshot))
		snapshots += 1
		if state.native.rsp != EMPTY_RSP {
			break
		}
	}
	testing.expect(t, snapshots >= 3)
	testing.expect_value(t, inspect(&system).native.rsp, 0x00FFFFFC)
}

@(test)
restore_rejects_old_snapshot_versions :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)

	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect_value(t, string(snapshot[:12]), "C32S\x10\x00\x00\x00\x00\x00\x00\x01")
	testing.expect_value(t, SNAPSHOT_SIZE, 57_248_652)
	// The working SCENE_SIZE is the second video word in the appended block.
	SCENE_SIZE_OFFSET :: 52_941_328
	testing.expect_value(t, string(snapshot[SCENE_SIZE_OFFSET:][:4]), "\x80\x02\xe0\x01")
	expected := inspect(&fork)
	for version in ([?]byte{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 255}) {
		snapshot[4] = version
		testing.expectf(t, !restore_snapshot(&fork, snapshot), "version %d accepted", version)
	}
	testing.expect(t, inspect(&fork) == expected)
}

@(test)
snapshot_restores_packed_control_image :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)

	// PASS_M A18 CTX FLAGS reads the last explicit bus result.
	program := microcode.empty_program()
	program.control[0] = 0x0000020978000400
	testing.expect(t, load_program(&system, &program))
	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect(t, restore_snapshot(&fork, snapshot))
	testing.expect_value(t, inspect(&fork).native.bus_profile, u32(cpu.BUS_PROFILE_V5_1))
	testing.expect_value(t, inspect(&fork).native.fault_control, 1)
	testing.expect_value(t, fork.version, 6)

	snapshot[SNAPSHOT_CPU_START + 8 * SNAPSHOT_CPU_PROFILE_WORD] = 0
	testing.expect(t, !restore_snapshot(&fork, snapshot))
	testing.expect_value(t, inspect(&fork).native.bus_profile, u32(cpu.BUS_PROFILE_V5_1))
}

@(private)
LEGACY_ROM_END :: 12 + 8 * 5552 + cpu.RAM_BYTES + cpu.ROM_BYTES

@(private)
legacy_snapshot_fixture :: proc(snapshot: []byte, version: u8, device_bytes: int) -> []byte {
	legacy := make([]byte, LEGACY_ROM_END + device_bytes)
	copy(legacy[:LEGACY_CPU_END], snapshot[:LEGACY_CPU_END])
	copy(legacy[LEGACY_CPU_END:], snapshot[SNAPSHOT_CPU_END:][:cpu.RAM_BYTES + cpu.ROM_BYTES + device_bytes])
	legacy[4] = version
	return legacy
}
