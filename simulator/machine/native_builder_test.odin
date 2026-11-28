package machine

import "core:testing"
import "cons32:native"
import cpu "cons32:simulator/bindings"

// Native programs built in memory as C32N images: opcode and operand words with labels
// resolved on finish, so these tests need no native assembler.
@(private)
Builder :: struct {
	version: int,
	words:   [dynamic]u32,
	labels:  map[string]u32,
	fixups:  [dynamic]Fixup,
}

@(private)
Fixup :: struct {
	index: int,
	label: string,
}

@(private)
op :: proc(builder: ^Builder, opcodes: ..native.Opcode) {
	for opcode in opcodes {
		append(&builder.words, u32(opcode))
	}
}

@(private)
lit :: proc(builder: ^Builder, value: u32) {
	append(&builder.words, u32(native.Opcode.LIT), value)
}

// Appends an opcode and its operand word, such as PICK 2 or LDL -4.
@(private)
with :: proc(builder: ^Builder, opcode: native.Opcode, operand: u32) {
	append(&builder.words, u32(opcode), operand)
}

@(private)
words :: proc(builder: ^Builder, values: ..u32) {
	append(&builder.words, ..values)
}

// Appends an opcode whose operand is a label's byte address, such as JMP or LIT of a handler.
@(private)
branch :: proc(builder: ^Builder, opcode: native.Opcode, label: string) {
	append(&builder.words, u32(opcode), 0)
	append(&builder.fixups, Fixup{len(builder.words) - 1, label})
}

@(private)
mark :: proc(builder: ^Builder, label: string) {
	builder.labels[label] = u32(len(builder.words) * 4)
}

// Returns the C32N image, owned by the caller, and releases the builder. A builder with
// version from 2 through v5.1 emits that header, any other version a v1 image.
@(private)
finish :: proc(builder: ^Builder) -> []byte {
	for fixup in builder.fixups {
		builder.words[fixup.index] = builder.labels[fixup.label]
	}
	image := make([]byte, native.HEADER_BYTES + 4 * len(builder.words))
	switch builder.version {
	case 2:
		copy(image, native.HEADER_V2)
	case 3:
		copy(image, native.HEADER_V3)
	case 4:
		copy(image, native.HEADER_V4)
	case 5:
		copy(image, native.HEADER_V5)
	case native.VERSION_V5_1:
		copy(image, native.HEADER_V5_1)
	case:
		copy(image, native.HEADER)
	}
	for word, index in builder.words {
		offset := native.HEADER_BYTES + 4 * index
		for lane in 0..<4 {
			image[offset + lane] = byte(word >> (8 * u32(lane)))
		}
	}
	delete(builder.words)
	delete(builder.labels)
	delete(builder.fixups)
	return image
}

// Loads the image and runs until the CPU halts or faults, or the clock count reaches limit.
@(private)
run_native :: proc(
	t: ^testing.T,
	system: ^Machine,
	image: []byte,
	limit: u64 = 1_000_000,
) -> State {
	defer delete(image)
	testing.expect(t, load_native(system, image))
	state := inspect(system)
	for state.phase != .Halted && state.phase != .Faulted && state.clocks < limit {
		result, ok := run_clocks(system, MAX_CLOCKS)
		testing.expect(t, ok)
		state = result.state
	}
	return state
}

// Native ISA v2 tests record results with STORE at RESULTS + 4 * index, top of stack first.
@(private)
RESULTS :: 0x3000

@(private)
record :: proc(builder: ^Builder, count: int, first := 0) {
	for index in first..<first + count {
		lit(builder, RESULTS + 4 * u32(index))
		op(builder, .STORE)
	}
}

@(private)
expect_ram :: proc(t: ^testing.T, system: ^Machine, address: u32, expected: []u32, loc := #caller_location) {
	for value, index in expected {
		word, ok := peek_ram_word(system, address + 4 * u32(index))
		testing.expectf(t, ok && word == value, "word %08X: got %08X, want %08X",
		                address + 4 * u32(index), word, value, loc = loc)
	}
}

// Runs a v2 builder on a fresh machine and expects a fault. A Micro_Trap must carry reason; the
// state is returned for further checks of what the trap left unchanged.
@(private)
expect_v2_fault :: proc(
	t: ^testing.T,
	builder: ^Builder,
	fault: cpu.Fault,
	reason: u64 = 0,
	loc := #caller_location,
) -> State {
	system: Machine
	if !testing.expect(t, init(&system), loc = loc) {
		return {}
	}
	defer destroy(&system)
	builder.version = 2
	state := run_native(t, &system, finish(builder))
	testing.expect_value(t, state.phase, cpu.Phase.Faulted, loc)
	testing.expect_value(t, state.fault, fault, loc)
	if fault == .Micro_Trap {
		testing.expect_value(t, (state.instruction >> 45) & 255, reason, loc)
	}
	return state
}

@(private)
Opcode_Name :: native.Opcode

// The two's complement word of a negative test value.
@(private)
neg :: proc(value: i32) -> u32 {
	return u32(value)
}
