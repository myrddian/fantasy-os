package native

import "core:fmt"
import "core:reflect"

// One decoded instruction as text parts, so a pane can lay out columns and label operands.
// An invalid word reports the mnemonic ".word", its value as the operand and a size of 4.
Instruction_Text :: struct {
	mnemonic: string,
	operand:  Maybe(u32),
	size:     int,
	valid:    bool,
}

// Decodes the instruction at pc for an image version. Words without a valid instruction or
// operand render as raw data.
decode_version :: proc(code: []byte, pc, version: int) -> (Instruction, bool) {
	last := LAST_V1_OPCODE
	switch version {
	case 2:
		last = LAST_V2_OPCODE
	case 3, 4:
		last = Opcode.SETTVEC
	case 5:
		last = Opcode.PAIRSET
	case VERSION_V5_1:
		last = Opcode.OUTW
	}
	instruction, error := decode(code, pc, last)
	if error == .Valid && instruction.size == 8 && operand_kind(instruction.op) == .Context {
		return instruction, context_code_valid(instruction.op, version, instruction.operand)
	}
	return instruction, error == .Valid
}

// Fewer than four bytes remain at pc. There is no word to show.
truncated :: proc(code: []byte, pc: int) -> bool {
	return pc < 0 || pc > len(code) - 4
}

// A pc with fewer than four bytes left is not valid, has no operand and the mnemonic "??".
// Its size is the bytes remaining (at least 1) so a caller's loop ends, or 0 when pc is at or
// past the end, where callers must stop.
describe :: proc(code: []byte, pc, version: int) -> Instruction_Text {
	if truncated(code, pc) {
		return {mnemonic = "??", size = max(0, min(len(code) - pc, 3))}
	}
	instruction, valid := decode_version(code, pc, version)
	if !valid {
		return {mnemonic = ".word", operand = word_at(code, pc), size = 4}
	}
	text := Instruction_Text{mnemonic = reflect.enum_string(instruction.op), size = instruction.size, valid = true}
	if instruction.size == 8 {
		text.operand = instruction.operand
	}
	return text
}

// Renders the instruction at pc so that assembling it reproduces the words. With fewer than
// four bytes at pc it renders nothing: the text is empty and the size is as in describe.
disassemble :: proc(code: []byte, pc, version: int, buffer: []byte) -> (string, int) {
	if truncated(code, pc) {
		return "", describe(code, pc, version).size
	}
	instruction, valid := decode_version(code, pc, version)
	switch {
	case !valid:
		return fmt.bprintf(buffer, ".word 0x%08X ; %08X\n", word_at(code, pc), pc), 4
	case instruction.size == 8 && operand_kind(instruction.op) == .Context:
		return fmt.bprintf(buffer, "%v %d ; %08X\n", instruction.op, instruction.operand, pc), 8
	case instruction.size == 8:
		return fmt.bprintf(buffer, "%v 0x%08X ; %08X\n", instruction.op, instruction.operand, pc), 8
	}
	return fmt.bprintf(buffer, "%v ; %08X\n", instruction.op, pc), 4
}
