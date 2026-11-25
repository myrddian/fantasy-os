package machine

import "core:testing"
import "cons32:microcode"
import cpu "cons32:simulator/bindings"

@(test)
boot_and_replay :: proc(t: ^testing.T) {
	first, second: Machine
	if !testing.expect(t, init(&first)) {
		return
	}
	defer destroy(&first)
	if !testing.expect(t, init(&second)) {
		return
	}
	defer destroy(&second)

	initial := inspect(&first)
	edge, ok := run_clocks(&first, 1)
	testing.expect(t, ok && edge.clocks == 1 && edge.retired == 0)
	testing.expect(t, edge.state.phase == .Read && edge.state.a[0] == 0)

	step := step_micro(&first)
	testing.expect(t, step.clocks == 2 && step.retired == 1)
	testing.expect(t, step.state.micro_pc == 1 && step.state.a[0] == 1)
	testing.expect(t, inspect(&second) == initial)

	result, ok_run := run_clocks(&first, MAX_CLOCKS)
	testing.expect(t, ok_run && result.clocks == 21 && result.retired == 7)
	testing.expect(t, result.state.phase == .Halted && result.state.micro_pc == 9)
	testing.expect(t, result.state.clocks == 24 && result.state.a[2] == 3)
	testing.expect(t, result.state.m[1] == 0x21)
	testing.expect(t, step_micro(&first).clocks == 0)

	_, too_many := run_clocks(&first, MAX_CLOCKS + 1)
	_, none := run_clocks(&first, 0)
	testing.expect(t, !too_many && !none && inspect(&first) == result.state)
	testing.expect(t, cpu.cons32_cpu_write_control(first.cpu_state, 0, microcode.jump(.HALT)) == 1)
	testing.expect(t, reset(&first))
	testing.expect(t, inspect(&first) == initial)
	replay, ok_replay := run_clocks(&first, 24)
	testing.expect(t, ok_replay && replay.state == result.state)
}

@(test)
dispatch_step_can_resume_at_clock_boundary :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	program := microcode.empty_program()
	program.control[0] = 0x802200000020 // DISPATCH ONE 0 1 0x20
	program.dispatch[0x21] = 0x13
	if !testing.expect(t, load_program(&system, &program)) {
		return
	}

	partial := step_micro(&system, 2)
	testing.expect(t, partial.clocks == 2 && partial.retired == 0)
	testing.expect(t, partial.state.phase == .Lookup && partial.state.micro_pc == 0)

	complete := step_micro(&system)
	testing.expect(t, complete.clocks == 2 && complete.retired == 1)
	testing.expect(t, complete.state.dispatch_index == 0x21 && complete.state.micro_pc == 0x13)
	testing.expect(t, complete.state.clocks == 4 && complete.state.phase == .Fetch)

	testing.expect(t, reset(&system))
	boot, ok := run_clocks(&system, 24)
	testing.expect(t, ok && boot.state.phase == .Halted && boot.state.a[2] == 3)
}

@(test)
memory_wait_reset_and_fault :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	program := microcode.empty_program()
	program.control[0] = 0x24220001e000 // STORE A0 ONE 15
	program.control[1] = 0x200018000000 // LOAD A0 A2
	if !testing.expect(t, load_program(&system, &program)) {
		return
	}

	waiting, ok := run_clocks(&system, 4)
	testing.expect(t, ok && waiting.retired == 0 && waiting.state.phase == .Bus_Wait)
	testing.expect(t, waiting.state.bus == {.Write, 0, 1, 15, 1})
	testing.expect(t, system.ram[0] == 0)
	testing.expect(t, reset(&system))
	testing.expect(t, inspect(&system).bus.command == .Idle)
	testing.expect(t, system.ram[0] == 0)

	testing.expect(t, load_program(&system, &program))
	write := step_micro(&system)
	testing.expect(t, write.clocks == 5 && write.retired == 1 && system.ram[0] == 1)
	read := step_micro(&system)
	testing.expect(t, read.clocks == 5 && read.retired == 1 && read.state.a[2] == 1)

	program.control[0] = microcode.alu(.PASS_M, 0, microcode.M_ONE, 1)
	program.control[1] = 0x200018000000 // LOAD A0 A2 from unaligned address 1
	testing.expect(t, load_program(&system, &program))
	_, _ = run_clocks(&system, 3)
	fault := step_micro(&system)
	testing.expect(t, fault.clocks == 4 && fault.retired == 0)
	testing.expect(t, fault.state.fault == .Memory_Error && fault.state.micro_pc == 1)
	testing.expect(t, fault.state.a[2] == 0 && system.ram[0] == 1)

	program.control[0] = microcode.jump(.JMP, 255)
	program.control[255] = microcode.store(0, microcode.M_ZERO, 15)
	testing.expect(t, load_program(&system, &program))
	_, _ = run_clocks(&system, 3)
	overflow := step_micro(&system)
	testing.expect(t, overflow.clocks == 3 && overflow.retired == 0)
	testing.expect(t, overflow.state.fault == .PC_Overflow && overflow.state.bus.command == .Idle)
	testing.expect(t, system.ram[0] == 1)
}

@(test)
rom_completes_on_sixth_edge :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	testing.expect(t, load_rom(&system, []byte{0x78, 0x56, 0x34, 0x12}))

	program := microcode.empty_program()
	program.control[0] = microcode.alu(.NOT, 0, 0, 1)
	program.control[1] = microcode.field(.DEPOSIT, 0, microcode.M_ZERO, 1, 0, 17)
	program.control[2] = microcode.load(0, 3)
	program.control[3] = microcode.store(0, microcode.M_ONE, 15)
	testing.expect(t, load_program(&system, &program))
	_, _ = run_clocks(&system, 6)

	read := step_micro(&system)
	testing.expect(t, read.clocks == 6 && read.retired == 1)
	testing.expect(t, read.state.a[2] == 0x12345678 && read.state.flags == 2)
	write := step_micro(&system)
	testing.expect(t, write.clocks == 4 && write.retired == 0 && write.state.fault == .Memory_Error)
	testing.expect(t, system.rom[0] == 0x78)
}

@(test)
restoring_pending_store_replays_memory_and_rom :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)

	program := microcode.empty_program()
	program.control[0] = microcode.store(0, microcode.M_ONE, 1)
	program.control[1] = microcode.load(0, 1)
	testing.expect(t, load_program(&system, &program))
	testing.expect(t, load_rom(&system, []byte{0x12, 0x34}))
	before, _ := run_clocks(&system, 4)

	snapshot := make([]byte, SNAPSHOT_SIZE)
	defer delete(snapshot)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect(t, restore_snapshot(&fork, snapshot))
	testing.expect(t, inspect(&fork) == before.state)

	expected, _ := run_clocks(&system, 20)
	actual, _ := run_clocks(&fork, 20)
	testing.expect(t, expected == actual && actual.state.a[0] == 1)
	testing.expect(t, fork.rom[1] == 0x34)

	snapshot[16] = 0xff // Invalid execution phase.
	snapshot[SNAPSHOT_CPU_END] = 0xff
	testing.expect(t, !restore_snapshot(&fork, snapshot))
	testing.expect(t, inspect(&fork) == actual.state && fork.ram[0] == 1)
}
