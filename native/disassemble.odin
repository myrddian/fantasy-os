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

// Decodes the instruction at pc for an image version. In a v2 or v3 image a word that is no
// instruction, or an instruction whose operand cannot be written in source, is not valid.
decode_version :: proc(code: []byte, pc, version: int) -> (Instruction, bool) {
	last := LAST_V1_OPCODE
	switch version {
	case 2:
		last = LAST_V2_OPCODE
	case 3:
		last = Opcode.SETTVEC
	}
	instruction, error := decode(code, pc, last)
	if error == .Valid && instruction.size == 8 && operand_kind(instruction.op) == .Context {
		return instruction, instruction.operand <= 7
	}
	return instruction, error == .Valid
}

// The word at pc, or 0 when fewer than four bytes remain, so a probe past the end cannot trap.
safe_word :: proc(code: []byte, pc: int) -> u32 {
	if pc < 0 || pc > len(code) - 4 {
		return 0
	}
	return word_at(code, pc)
}

describe :: proc(code: []byte, pc, version: int) -> Instruction_Text {
	instruction, valid := decode_version(code, pc, version)
	if !valid {
		return {mnemonic = ".word", operand = safe_word(code, pc), size = 4}
	}
	text := Instruction_Text{mnemonic = reflect.enum_string(instruction.op), size = instruction.size, valid = true}
	if instruction.size == 8 {
		text.operand = instruction.operand
	}
	return text
}

// Renders the instruction at pc so that assembling it reproduces the words.
disassemble :: proc(code: []byte, pc, version: int, buffer: []byte) -> (string, int) {
	instruction, valid := decode_version(code, pc, version)
	switch {
	case !valid:
		return fmt.bprintf(buffer, ".word 0x%08X ; %08X\n", safe_word(code, pc), pc), 4
	case instruction.size == 8 && operand_kind(instruction.op) == .Context:
		return fmt.bprintf(buffer, "%v %d ; %08X\n", instruction.op, instruction.operand, pc), 8
	case instruction.size == 8:
		return fmt.bprintf(buffer, "%v 0x%08X ; %08X\n", instruction.op, instruction.operand, pc), 8
	}
	return fmt.bprintf(buffer, "%v ; %08X\n", instruction.op, pc), 4
}
