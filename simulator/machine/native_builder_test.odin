package machine

import "core:testing"
import "cons32:native"

// Native programs built in memory as C32N images: opcode and operand words with labels
// resolved on finish, so these tests need no native assembler.
@(private)
Builder :: struct {
	words:  [dynamic]u32,
	labels: map[string]u32,
	fixups: [dynamic]Fixup,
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

@(private)
branch :: proc(builder: ^Builder, opcode: native.Opcode, label: string) {
	append(&builder.words, u32(opcode), 0)
	append(&builder.fixups, Fixup{len(builder.words) - 1, label})
}

@(private)
mark :: proc(builder: ^Builder, label: string) {
	builder.labels[label] = u32(len(builder.words) * 4)
}

// Returns the C32N image, owned by the caller, and releases the builder.
@(private)
finish :: proc(builder: ^Builder) -> []byte {
	for fixup in builder.fixups {
		builder.words[fixup.index] = builder.labels[fixup.label]
	}
	image := make([]byte, len(native.HEADER) + 4 * len(builder.words))
	copy(image, native.HEADER)
	for word, index in builder.words {
		offset := len(native.HEADER) + 4 * index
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
