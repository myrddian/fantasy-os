package machine

import "core:bytes"
import "core:testing"
import "cons32:native"
import cpu "cons32:simulator/bindings"

@(private)
BLOCK_BUFFER :: 0x7000

// Emit literal opcode words to keep the guest cases independent of the assembler's enum.
@(private)
emit_block :: proc(b: ^Builder, dst, source, count, opcode: u32) {
	lit(b, dst)
	lit(b, source)
	lit(b, count)
	words(b, opcode)
}

@(test)
v5_1_moves_preserve_overlap_and_neighbours :: proc(t: ^testing.T) {
	Move :: struct {
		dst, source, bytes, count, opcode: u32,
	}
	cases := [?]Move{
		{12, 4, 260, 65, 0x3e},
		{4, 12, 260, 65, 0x3e},
		{5, 2, 73, 73, 0x3f},
		{2, 5, 73, 73, 0x3f},
		{100, 2, 61, 0x8000003d, 0x3f},
		{2, 2, 73, 73, 0x3f},
	}
	for moving in cases {
		system: Machine
		if !testing.expect(t, init(&system)) {
			return
		}
		defer destroy(&system)
		b := Builder{version = native.VERSION_V5_1}
		emit_block(&b, BLOCK_BUFFER + moving.dst, BLOCK_BUFFER + moving.source, moving.count, moving.opcode)
		op(&b, .HALT)
		image := finish(&b)
		defer delete(image)
		if !testing.expect(t, load_native(&system, image)) {
			return
		}

		initial: [288]u8
		for &value, index in initial {
			value = u8(19 * index + 3)
		}
		expected := initial
		w := moving.bytes
		copy(expected[moving.dst:moving.dst + w], initial[moving.source:moving.source + w])
		mem := system.ram[BLOCK_BUFFER:BLOCK_BUFFER + len(initial)]
		copy(mem, initial[:])

		result, reason := run_until(&system, 16_000)
		testing.expect_value(t, reason, Stop_Reason.Halted)
		testing.expect_value(t, result.state.native.tos, u32(0))
		testing.expect(t, bytes.equal(mem, expected[:]))
	}
}

@(test)
v5_1_fill_and_fixed_port :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{version = native.VERSION_V5_1}
	emit_block(&b, BLOCK_BUFFER, 0x11223344, 35, 0x40)
	record(&b, 1, 0)
	emit_block(&b, BLOCK_BUFFER + 1, 0x12a5, 65, 0x41)
	record(&b, 1, 1)
	poke(&b, 0, 0xF005B000)
	for index in 0..<u32(35) {
		poke(&b, 0x80001000 + index, 0x9000 + 4 * index)
	}
	emit_block(&b, 0xF005B004, 0x9000, 35, 0x42)
	record(&b, 1, 2)
	lit(&b, 0xF005B000)
	op(&b, .LOAD)
	record(&b, 1, 3)
	poke(&b, 0, 0xF005B000)
	for index in 0..<35 {
		lit(&b, 0xF005B004)
		op(&b, .LOAD)
		record(&b, 1, 4 + index)
	}
	op(&b, .HALT)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	expect_ram(t, &system, RESULTS, {0, 0, 0, 140})
	for index in 0..<u32(35) {
		expect_ram(t, &system, RESULTS + 16 + 4 * index, {0x80001000 + index})
	}
	for index in 0..<140 {
		if index >= 1 && index < 66 {
			testing.expect_value(t, system.ram[BLOCK_BUFFER + index], u8(0xa5))
		} else {
			testing.expect_value(t, system.ram[BLOCK_BUFFER + index], u8(u32(0x11223344) >> u32(8 * (index % 4))))
		}
	}
	testing.expect_value(t, system.ram[BLOCK_BUFFER + 140], u8(0))
}

@(test)
v5_1_block_zero_and_v5_0_gate :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{version = native.VERSION_V5_1}
	lit(&b, 0xdeadbeef)
	for opcode in 0x3e..<u32(0x43) {
		emit_block(&b, 0xffffffff, 0xffffffff, 0, opcode)
		record(&b, 1, int(opcode - 0x3e))
	}
	op(&b, .HALT)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	expect_ram(t, &system, RESULTS, {0, 0, 0, 0, 0})
	testing.expect_value(t, state.native.tos, u32(0xdeadbeef))

	b = Builder{version = 5}
	emit_block(&b, BLOCK_BUFFER, 0x11, 2, 0x40)
	op(&b, .HALT)
	state = run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Faulted)
	testing.expect_value(t, state.fault, cpu.Fault.Dispatch_Missing)
	expect_ram(t, &system, BLOCK_BUFFER, {0, 0})
}

@(test)
v5_1_block_validation_is_before_transfer :: proc(t: ^testing.T) {
	Case :: struct {
		dst, source, count, opcode, reason, fault_address: u32,
	}
	cases := [?]Case{
		{0xfffffff0, 0x99, 32, 0x41, 15, 0},
		{BLOCK_BUFFER, 0x99, 0x40000001, 0x40, 15, 0},
		{BLOCK_BUFFER, 0x99, 0x80000001, 0x40, 15, 0},
		{BLOCK_BUFFER, BLOCK_BUFFER, 0x80000001, 0x3e, 15, 0},
		{BLOCK_BUFFER, BLOCK_BUFFER, 0x80000000, 0x3f, 15, 0},
		{0x00effff4, 0x99, 1, 0x40, 15, 0},
		{BLOCK_BUFFER, 0x00effff8, 1, 0x3e, 15, 0},
		{BLOCK_BUFFER + 1, 0x99, 1, 0x40, 12, BLOCK_BUFFER + 1},
		{BLOCK_BUFFER, BLOCK_BUFFER + 5, 1, 0x3e, 12, BLOCK_BUFFER + 5},
		{0xF005B004, 0x00fffffc, 2, 0x42, 15, 0},
		{BLOCK_BUFFER, BLOCK_BUFFER + 8, 1, 0x42, 15, 0},
	}
	for entry in cases {
		system: Machine
		if !testing.expect(t, init(&system)) {
			return
		}
		defer destroy(&system)
		b := Builder{version = native.VERSION_V5_1}
		install(&b)
		poke(&b, 0xabcdef01, BLOCK_BUFFER)
		lit(&b, entry.dst)
		lit(&b, entry.source)
		lit(&b, entry.count)
		trap_pc := u32(len(b.words) * 4)
		words(&b, entry.opcode)
		op(&b, .HALT)
		halting_handler(&b)
		state := run_native(t, &system, finish(&b))
		expected := initial_frame(entry.reason, trap_pc)
		expected.dsp -= 12
		expected.fault_address = entry.fault_address
		expect_delivered(t, &system, state, expected)
		expect_ram(t, &system, expected.dsp, {entry.count, entry.source, entry.dst})
		expect_ram(t, &system, BLOCK_BUFFER, {0xabcdef01})
	}
}

@(test)
v5_1_block_underflow_and_opcode_alias :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{version = native.VERSION_V5_1}
	install(&b)
	lit(&b, 100)
	lit(&b, 101)
	trap_pc := u32(len(b.words) * 4)
	words(&b, 0x3e)
	halting_handler(&b)
	state := run_native(t, &system, finish(&b))
	expected := initial_frame(1, trap_pc)
	expected.dsp -= 8
	expect_delivered(t, &system, state, expected)
	expect_ram(t, &system, expected.dsp, {101, 100})

	b = Builder{version = native.VERSION_V5_1}
	install(&b)
	branch(&b, .LIT, "block")
	lit(&b, 0)
	lit(&b, 1)
	mark(&b, "block")
	trap_pc = b.labels["block"]
	words(&b, 0x40)
	halting_handler(&b)
	state = run_native(t, &system, finish(&b))
	expected = initial_frame(15, trap_pc)
	expected.dsp -= 12
	expect_delivered(t, &system, state, expected)
	expect_ram(t, &system, trap_pc, {0x40})
}

@(test)
v5_1_block_reports_partial_bus_progress :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{version = native.VERSION_V5_1}
	install(&b)
	poke(&b, 0x44332211, 0x00fffffc)
	poke(&b, 0xdeadbeef, BLOCK_BUFFER)
	lit(&b, BLOCK_BUFFER)
	lit(&b, 0x00fffffe)
	lit(&b, 4)
	trap_pc := u32(len(b.words) * 4)
	words(&b, 0x3f)
	op(&b, .HALT)
	halting_handler(&b)
	state := run_native(t, &system, finish(&b))
	expected := initial_frame(12, trap_pc)
	expected.dsp -= 12
	expected.fault_address = 0x01000000
	expect_delivered(t, &system, state, expected)
	expect_ram(t, &system, expected.dsp, {2, 0x01000000, BLOCK_BUFFER + 2})
	expect_ram(t, &system, BLOCK_BUFFER, {0xdead4433})
}
