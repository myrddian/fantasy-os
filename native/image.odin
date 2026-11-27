package native

import "core:encoding/endian"

// C32N headers (spec/isa/native-v1.md to native-v5.md): magic, version and three zero bytes.
// A v3 image has the v2 layout and size limit. V4 and v5 use the layout of the RAM size.
HEADER :: "C32N\x01\x00\x00\x00"
HEADER_V2 :: "C32N\x02\x00\x00\x00"
HEADER_V3 :: "C32N\x03\x00\x00\x00"
HEADER_V4 :: "C32N\x04\x00\x00\x00"
HEADER_V5 :: "C32N\x05\x00\x00\x00"
HEADER_BYTES :: len(HEADER)
// The v1 code region holds 262,144 words. A v2 image fills up to the 12 MiB code region.
MAX_CODE_BYTES :: 0x00100000
MAX_CODE_BYTES_V2 :: 0x00C00000
MAX_IMAGE_BYTES :: HEADER_BYTES + MAX_CODE_BYTES_V2
// A v4 image ends at or below T - V4_STACK_BYTES, where the default data stack begins.
V4_STACK_BYTES :: 0x00200000
DATA_BOTTOM :: 0x00300000
DATA_TOP :: 0x003f0000

Opcode :: enum u32 {
	HALT, LIT, DUP, DROP, SWAP, ADD, SUB, AND, OR, XOR, EQ, ULT,
	LOAD, STORE, JMP, JZ, CALL, RET, CONS, CAR, CDR, TAG, FIX, UNFIX,
	// Native ISA v2, opcodes 18-3B.
	LOADB, LOADBS, STOREB, LOADH, LOADHS, STOREH, SHL, SHR, SAR, MUL, DIV, MOD, DIVU, MODU,
	NEG, NOT, LT, GT, LE, OVER, ROT, PICK, CALLI, JMPI, ENTER, LEAVE, LDL, STL, LEAL,
	EI, DI, IRET, SETIVEC, RDCTX, WRCTX, SPILL,
	// Native ISA v3, opcode 3C.
	SETTVEC,
	// Native ISA v5, opcode 3D.
	PAIRSET,
}

LAST_V1_OPCODE :: Opcode.UNFIX
LAST_V2_OPCODE :: Opcode.SPILL
#assert(u32(Opcode.LOADB) == 0x18 && u32(Opcode.SPILL) == 0x3B && u32(Opcode.SETTVEC) == 0x3C)
#assert(u32(Opcode.PAIRSET) == 0x3D)

// Literal operands take any 32-bit word, Address operands a branch target and Context
// operands an RDCTX or WRCTX register code.
Operand :: enum {None, Literal, Address, Context}

Instruction :: struct {
	op:      Opcode,
	operand: u32,
	size:    int,
}

Validation :: enum {Valid, Image_Size, Opcode, Missing_Operand, Branch_Target}

operand_kind :: proc(op: Opcode) -> Operand {
	#partial switch op {
	case .LIT, .PICK, .ENTER, .LDL, .STL, .LEAL:
		return .Literal
	case .JMP, .JZ, .CALL:
		return .Address
	case .RDCTX, .WRCTX:
		return .Context
	case:
		return .None
	}
}

// ISA v5 adds three read-only context selectors for the pair tuple.
context_code_limit :: proc(op: Opcode, version: int) -> u32 {
	return 10 if op == .RDCTX && version >= 5 else 7
}

word_at :: proc(code: []byte, offset: int) -> u32 {
	value, _ := endian.get_u32(code[offset:offset + 4], .Little)
	return value
}

// Decodes the instruction at offset. last is the highest opcode the image version allows.
decode :: proc(code: []byte, offset: int, last := LAST_V1_OPCODE) -> (Instruction, Validation) {
	if offset < 0 || offset > len(code) - 4 {
		return {}, .Image_Size
	}
	word := word_at(code, offset)
	if word > u32(last) {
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

// Returns the code after the header and the image version, 1 to 5, or version 0 when the
// header is not a C32N header this package knows.
unpack :: proc(image: []byte) -> (code: []byte, version: int) {
	if len(image) < HEADER_BYTES {
		return nil, 0
	}
	switch string(image[:HEADER_BYTES]) {
	case HEADER:
		return image[HEADER_BYTES:], 1
	case HEADER_V2:
		return image[HEADER_BYTES:], 2
	case HEADER_V3:
		return image[HEADER_BYTES:], 3
	case HEADER_V4:
		return image[HEADER_BYTES:], 4
	case HEADER_V5:
		return image[HEADER_BYTES:], 5
	}
	return nil, 0
}

// A v2 or v3 image mixes code and data, so only its size is checked (spec/isa/native-v2.md).
validate_v2 :: proc(code: []byte) -> Validation {
	if len(code) == 0 || len(code) > MAX_CODE_BYTES_V2 || len(code) % 4 != 0 {
		return .Image_Size
	}
	return .Valid
}

// A v4 image is checked like a v2 one, against the limit of the RAM it loads into
// (spec/isa/native-v4.md#native-image).
validate_v4 :: proc(code: []byte, max_code_bytes: int) -> Validation {
	if len(code) == 0 || len(code) > max_code_bytes || len(code) % 4 != 0 {
		return .Image_Size
	}
	return .Valid
}

// Checks a v1 image: encodings, extent and branch targets at instruction boundaries.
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
