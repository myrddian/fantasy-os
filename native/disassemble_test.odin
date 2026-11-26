package native

import "core:fmt"
import "core:testing"

put_word :: proc(code: []byte, offset: int, value: u32) {
	for index in 0 ..< 4 {
		code[offset + index] = u8(value >> uint(8 * index))
	}
}

// Every v3 opcode renders as the original disassembler did: mnemonic, an operand for the
// opcodes that carry one, then the offset after a semicolon.
@(test)
test_every_v3_opcode :: proc(t: ^testing.T) {
	for op in Opcode.HALT ..= Opcode.SETTVEC {
		code: [8]byte
		put_word(code[:], 0, u32(op))
		put_word(code[:], 4, 7)
		buffer: [64]byte
		text, size := disassemble(code[:], 0, 3, buffer[:])
		want_size := 4
		want := fmt.tprintf("%v ; %08X\n", op, 0)
		if operand_kind(op) != .None {
			want_size = 8
			want = fmt.tprintf("%v 0x%08X ; %08X\n", op, 7, 0)
			if operand_kind(op) == .Context {
				want = fmt.tprintf("%v %d ; %08X\n", op, 7, 0)
			}
		}
		testing.expect_value(t, text, want)
		testing.expect_value(t, size, want_size)
		described := describe(code[:], 0, 3)
		testing.expect(t, described.valid)
		testing.expect_value(t, described.size, want_size)
		testing.expect_value(t, described.mnemonic, fmt.tprintf("%v", op))
	}
}

@(test)
test_context_operand_above_seven_is_a_word :: proc(t: ^testing.T) {
	code: [8]byte
	put_word(code[:], 0, u32(Opcode.RDCTX))
	put_word(code[:], 4, 8)
	buffer: [64]byte
	text, size := disassemble(code[:], 0, 3, buffer[:])
	testing.expect_value(t, text, fmt.tprintf(".word 0x%08X ; 00000000\n", u32(Opcode.RDCTX)))
	testing.expect_value(t, size, 4)
	described := describe(code[:], 0, 3)
	testing.expect(t, !described.valid)
	testing.expect_value(t, described.size, 4)
	testing.expect_value(t, described.mnemonic, ".word")
}

@(test)
test_version_limits_the_opcodes :: proc(t: ^testing.T) {
	code: [4]byte
	put_word(code[:], 0, u32(Opcode.SETTVEC))
	buffer: [64]byte
	text, size := disassemble(code[:], 0, 2, buffer[:])
	testing.expect_value(t, text, ".word 0x0000003C ; 00000000\n")
	testing.expect_value(t, size, 4)
	testing.expect(t, !describe(code[:], 0, 2).valid)
	testing.expect(t, describe(code[:], 0, 3).valid)
}

@(test)
test_describe_reports_operand_and_size :: proc(t: ^testing.T) {
	code: [8]byte
	put_word(code[:], 0, u32(Opcode.LIT))
	put_word(code[:], 4, 0x1234)
	described := describe(code[:], 0, 3)
	testing.expect_value(t, described.size, 8)
	operand, has_operand := described.operand.?
	testing.expect(t, has_operand)
	testing.expect_value(t, operand, 0x1234)
	plain := describe(code[:], 0, 1)
	testing.expect(t, plain.valid)
	put_word(code[:], 0, u32(Opcode.DUP))
	none := describe(code[:], 0, 3)
	testing.expect_value(t, none.size, 4)
	_, has := none.operand.?
	testing.expect(t, !has)
}

@(test)
test_past_the_end_is_not_valid :: proc(t: ^testing.T) {
	code: [2]byte
	described := describe(code[:], 0, 3)
	testing.expect(t, !described.valid)
	testing.expect_value(t, described.size, 4)
}
