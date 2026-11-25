package native

import "core:encoding/endian"

HEADER :: "C32N\x01\x00\x00\x00"
MAX_CODE_BYTES :: 0x00100000
MAX_IMAGE_BYTES :: len(HEADER) + MAX_CODE_BYTES
DATA_BOTTOM :: 0x00300000
DATA_TOP :: 0x003f0000

Opcode :: enum u32 {
	HALT, LIT, DUP, DROP, SWAP, ADD, SUB, AND, OR, XOR, EQ, ULT,
	LOAD, STORE, JMP, JZ, CALL, RET, CONS, CAR, CDR, TAG, FIX, UNFIX,
}

Operand :: enum {None, Literal, Address}

Instruction :: struct {
	op:      Opcode,
	operand: u32,
	size:    int,
}

Validation :: enum {Valid, Image_Size, Opcode, Missing_Operand, Branch_Target}

operand_kind :: proc(op: Opcode) -> Operand {
	#partial switch op {
	case .LIT:
		return .Literal
	case .JMP, .JZ, .CALL:
		return .Address
	case:
		return .None
	}
}

word_at :: proc(code: []byte, offset: int) -> u32 {
	value, _ := endian.get_u32(code[offset:offset + 4], .Little)
	return value
}

decode :: proc(code: []byte, offset: int) -> (Instruction, Validation) {
	if offset < 0 || offset > len(code) - 4 {
		return {}, .Image_Size
	}
	word := word_at(code, offset)
	if word > u32(Opcode.UNFIX) {
		return {}, .Opcode
	}
	instruction := Instruction{op = Opcode(word), size = 4}
	if operand_kind(instruction.op) != .None {
		if offset > len(code) - 8 {
			return {}, .Missing_Operand
		}
		instruction.size = 8
		instruction.operand = word_at(code, offset + 4)
	}
	return instruction, .Valid
}

unpack :: proc(image: []byte) -> ([]byte, bool) {
	if len(image) < len(HEADER) || string(image[:len(HEADER)]) != HEADER {
		return nil, false
	}
	return image[len(HEADER):], true
}

validate :: proc(code: []byte) -> (int, Validation) {
	if len(code) == 0 || len(code) > MAX_CODE_BYTES || len(code) % 4 != 0 {
		return 0, .Image_Size
	}
	// One bit per possible instruction address, including holes for operand words.
	starts: [MAX_CODE_BYTES / 32]u8
	offset := 0
	for offset < len(code) {
		instruction, error := decode(code, offset)
		if error != .Valid {
			return offset, error
		}
		starts[offset / 32] |= 1 << u32(offset / 4 % 8)
		offset += instruction.size
	}
	offset = 0
	for offset < len(code) {
		instruction, _ := decode(code, offset)
		if operand_kind(instruction.op) == .Address {
			target := instruction.operand
			if target >= u32(len(code)) || target % 4 != 0 ||
			   (starts[target / 32] & (1 << (target / 4 % 8))) == 0 {
				return offset, .Branch_Target
			}
		}
		offset += instruction.size
	}
	return 0, .Valid
}
