package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// Interrupts, context registers and image selection of native ISA v2 (spec/isa/native-v2.md).

TIMER0_PERIOD :: 0xF0052000
IRQ_ENABLE :: 0xF005A004
IRQ_ACK :: 0xF005A008
COUNTER :: RESULTS + 0x40

@(private = "file")
write_word :: proc(b: ^Builder, value, address: u32) {
	lit(b, value)
	lit(b, address)
	op(b, .STORE)
}

// The handler counts in RAM, records RSP and IE as it sees them, acknowledges timer 0 at the
// controller and returns.
@(private = "file")
counting_handler :: proc(b: ^Builder) {
	mark(b, "handler")
	lit(b, COUNTER)
	op(b, .LOAD)
	lit(b, 1)
	op(b, .ADD)
	lit(b, COUNTER)
	op(b, .STORE)
	with(b, .RDCTX, 1)
	record(b, 1, 0)
	with(b, .RDCTX, 7)
	record(b, 1, 1)
	write_word(b, 1, IRQ_ACK)
	op(b, .IRET)
}

// Timer 0 expires every PERIOD edges. The main loop counts on the data stack until the handler
// has run N times. The halt comes within a few hundred clocks of the N-th expiry, so the clock
// count lies between N and N + 1 periods, and exactly N expiries happened.
@(test)
interrupt_round_trip :: proc(t: ^testing.T) {
	PERIOD :: 1000
	N :: 5
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	branch(&b, .LIT, "handler")
	op(&b, .SETIVEC)
	lit(&b, 0)
	write_word(&b, PERIOD, TIMER0_PERIOD)
	write_word(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	mark(&b, "loop")
	lit(&b, 1)
	op(&b, .ADD)
	lit(&b, COUNTER)
	op(&b, .LOAD)
	lit(&b, N)
	op(&b, .EQ)
	branch(&b, .JZ, "loop")
	op(&b, .DI)
	write_word(&b, 0, TIMER0_PERIOD)
	op(&b, .HALT)
	counting_handler(&b)
	b.version = 2
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect(t, state.clocks > N * PERIOD && state.clocks < (N + 1) * PERIOD)
	expect_ram(t, &system, COUNTER, {N})
	// The handler ran on the task's stacks with NPC pushed and IE clear.
	expect_ram(t, &system, RESULTS, {0x00FFFFFC, 0})
	testing.expect_value(t, state.native.dsp, 0x00EFFFFC)
	testing.expect_value(t, state.native.rsp, 0x01000000)
	loops, _ := native_tos(&system)
	testing.expect(t, loops > 50)
	testing.expect_value(t, cpu.cons32_cpu_observe(system.cpu_state, .IE), 0)
}

// An interrupt taken at a HALT returns to it. The handler disables its source, so the second
// HALT dispatch finds no interrupt.
@(test)
interrupt_at_halt :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	branch(&b, .LIT, "handler")
	op(&b, .SETIVEC)
	write_word(&b, 1, TIMER0_PERIOD)
	write_word(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	mark(&b, "halt")
	op(&b, .HALT)
	mark(&b, "handler")
	write_word(&b, 0, IRQ_ENABLE)
	lit(&b, 1)
	lit(&b, COUNTER)
	op(&b, .STORE)
	op(&b, .IRET)
	b.version = 2
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	expect_ram(t, &system, COUNTER, {1})
	testing.expect_value(t, state.native.rsp, 0x01000000)
	testing.expect_value(t, cpu.cons32_cpu_observe(system.cpu_state, .IE), 1)
}

@(test)
no_handler_traps_10 :: proc(t: ^testing.T) {
	b: Builder
	write_word(&b, 1, TIMER0_PERIOD)
	write_word(&b, 1, IRQ_ENABLE)
	op(&b, .EI)
	mark(&b, "spin")
	branch(&b, .JMP, "spin")
	state := expect_v2_fault(t, &b, .Micro_Trap, 10)
	testing.expect_value(t, state.native.npc, 2 * 20 + 4) // the interrupted JMP
	testing.expect_value(t, state.native.rsp, 0x01000000)
}

@(test)
ctx_registers :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	for code in 0..<u32(8) {
		with(&b, .RDCTX, code)
		record(&b, 1, int(code))
	}
	write_read :: proc(b: ^Builder, value, code: u32, index: int) {
		lit(b, value)
		with(b, .WRCTX, code)
		with(b, .RDCTX, code)
		record(b, 1, index)
	}
	write_read(&b, 3, 7, 8) // IE takes bit 0
	write_read(&b, 0, 7, 9)
	write_read(&b, 0x00D00000, 2, 10)
	write_read(&b, 0x00F00100, 4, 11)
	write_read(&b, 0x00FFFF00, 5, 12)
	write_read(&b, 0x01000000, 5, 13)
	write_read(&b, 0x00FFFFF0, 1, 14)
	write_read(&b, 0x01000000, 1, 15)
	write_read(&b, 0x00123450, 6, 16)
	op(&b, .HALT)
	state := run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, {
		0x00F00000, 0x01000000, 0x00E00000, 0x00F00000, 0x00F00000, 0x01000000, 0x01000000, 0,
		1, 0, 0x00D00000, 0x00F00100, 0x00FFFF00, 0x01000000, 0x00FFFFF0, 0x01000000, 0x00123450,
	})
	testing.expect_value(t, state.native.ds_limit, 0x00D00000)
	testing.expect_value(t, state.native.rs_limit, 0x00F00100)
	testing.expect_value(t, state.a[9], 0x00E00000) // WRCTX 2 leaves the pair heap end
	testing.expect_value(t, state.a[12], 0x00123450)
}

@(test)
ctx_stack_switch :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	// SPILL writes 3 2 1 to their homes, so the stack survives WRCTX 0 of the same DSP.
	b: Builder
	lit(&b, 1)
	lit(&b, 2)
	lit(&b, 3)
	op(&b, .SPILL)
	with(&b, .RDCTX, 0) // 00EFFFF4
	with(&b, .WRCTX, 0)
	op(&b, .ADD, .ADD)
	record(&b, 1, 0)
	// Without SPILL the entries are discarded and their homes hold what SPILL left there.
	lit(&b, 5)
	lit(&b, 6)
	with(&b, .RDCTX, 0) // 00EFFFF8
	with(&b, .WRCTX, 0)
	record(&b, 2, 1)
	// WRCTX 3 pops its operand, then discards the unspilled 9, so its home shows the 2 spilled
	// there earlier. The spilled 6 remains below it.
	lit(&b, 6)
	op(&b, .SPILL)
	lit(&b, 9)
	lit(&b, 0x00F00000)
	with(&b, .WRCTX, 3)
	with(&b, .RDCTX, 0)
	record(&b, 3, 3)
	op(&b, .SPILL) // Empty: nothing visible.
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, {6, 2, 1, 0x00EFFFF8, 2, 6})
	expect_ram(t, &system, 0x00EFFFF4, {3, 2, 6})
}

@(test)
ctx_invalid_code :: proc(t: ^testing.T) {
	read: Builder
	with(&read, .RDCTX, 8)
	testing.expect_value(t, expect_v2_fault(t, &read, .Micro_Trap, 11).native.dsp, 0x00F00000)

	// Reason 11 comes before the stack check that an empty WRCTX would fail.
	for code in ([?]u32{8, 0x100, 0xFFFFFFFF}) {
		write: Builder
		with(&write, .WRCTX, code)
		expect_v2_fault(t, &write, .Micro_Trap, 11)
	}
}

// v1 images keep the v1 microprogram: higher opcodes are rejected by the loader, and one written
// at run time faults through its unset dispatch entry. v2 images are checked only for size.
@(test)
v1_images_unchanged :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	rejected: Builder
	op(&rejected, .LOADB, .HALT)
	image := finish(&rejected)
	testing.expect(t, !load_native(&system, image))
	delete(image)

	patched: Builder
	lit(&patched, 0x18)
	lit(&patched, 28)
	op(&patched, .STORE)
	branch(&patched, .JMP, "patched")
	mark(&patched, "patched")
	op(&patched, .HALT)
	state := run_native(t, &system, finish(&patched))
	testing.expect_value(t, state.fault, cpu.Fault.Dispatch_Missing)

	data: Builder
	data.version = 2
	words(&data, 0xFFFFFFFF, u32(Opcode_Name.HALT))
	image = finish(&data)
	testing.expect(t, load_native(&system, image))
	testing.expect(t, !load_native(&system, image[:len(image) - 1]))
	testing.expect(t, !load_native(&system, image[:8]))
	delete(image)
}
