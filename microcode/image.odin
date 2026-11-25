package microcode

WORD_COUNT :: 256
DISPATCH_COUNT :: 256
DISPATCH_UNSET :: 256
SCRATCH_COUNT :: 16
M_ZERO :: SCRATCH_COUNT
M_ONE :: SCRATCH_COUNT + 1
DEST_DISCARD :: 0
IMAGE_HEADER :: "C32U\x01\x00\x00\x00"
IMAGE_SIZE :: len(IMAGE_HEADER) + 6 * WORD_COUNT + 2 * DISPATCH_COUNT

Program :: struct {
	control:  [WORD_COUNT]u64,
	dispatch: [DISPATCH_COUNT]u16,
}

Micro_Class :: enum u64 {ALU, JUMP, DISPATCH, BYTE}
Alu_Op :: enum u64 {PASS_A, PASS_M, ADD, SUB, AND, OR, XOR, NOT}
LOAD_OP :: 8
STORE_OP :: 9
Byte_Op :: enum u64 {EXTRACT, DEPOSIT}
Jump_Op :: enum u64 {JMP, JZ, JNZ, JN, JNN, JC, JNC, HALT = 8, CALL, RET, TRAP}

empty_program :: proc() -> Program {
	program: Program
	for &word in program.control {
		word = jump(.HALT)
	}
	for &target in program.dispatch {
		target = DISPATCH_UNSET
	}
	return program
}

image_bytes :: proc(program: ^Program) -> [IMAGE_SIZE]byte {
	data: [IMAGE_SIZE]byte
	copy(data[:], string(IMAGE_HEADER))
	offset := len(IMAGE_HEADER)
	for word in program.control {
		for index in 0..<6 {
			data[offset + index] = byte(word >> u32(8 * index))
		}
		offset += 6
	}
	for target in program.dispatch {
		data[offset] = byte(target)
		data[offset + 1] = byte(target >> 8)
		offset += 2
	}
	return data
}

read_image :: proc(data: []byte) -> (Program, bool) {
	if len(data) != IMAGE_SIZE || string(data[:len(IMAGE_HEADER)]) != IMAGE_HEADER {
		return {}, false
	}

	program: Program
	offset := len(IMAGE_HEADER)
	for &word in program.control {
		for index in 0..<6 {
			word |= u64(data[offset + index]) << u32(8 * index)
		}
		offset += 6
	}
	for &target in program.dispatch {
		target = u16(data[offset]) | u16(data[offset + 1]) << 8
		offset += 2
	}
	return program, true
}

alu :: proc(operation: Alu_Op, a, m, destination: u64) -> u64 {
	return u64(Micro_Class.ALU) << 46 | u64(operation) << 42 | a << 38 |
	       m << 33 | destination << 27
}

load :: proc(a, destination: u64) -> u64 {
	return u64(LOAD_OP) << 42 | a << 38 | destination << 27
}

store :: proc(a, m, lanes: u64) -> u64 {
	return u64(STORE_OP) << 42 | a << 38 | m << 33 | lanes << 13
}

field :: proc(operation: Byte_Op, a, m, destination, position, width: u64) -> u64 {
	return u64(Micro_Class.BYTE) << 46 | u64(operation) << 42 | a << 38 |
	       m << 33 | destination << 27 | position << 22 | (width - 1) << 17
}

jump :: proc(operation: Jump_Op, target: u64 = 0) -> u64 {
	return u64(Micro_Class.JUMP) << 46 | u64(operation) << 42 | target
}

dispatch :: proc(m, position, width, table_base: u64) -> u64 {
	return u64(Micro_Class.DISPATCH) << 46 | m << 33 |
	       position << 22 | (width - 1) << 17 | table_base
}
