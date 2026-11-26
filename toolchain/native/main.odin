package native_tool

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:native"

// Source for the largest v1 image fits easily. v2 sources are held to the same bound.
MAX_SOURCE_BYTES :: 8 * native.MAX_CODE_BYTES

main :: proc() {
	if len(os.args) != 3 || (os.args[1] != "asm" && os.args[1] != "disasm") {
		fmt.eprintln("Usage:")
		fmt.eprintln("  cons32-native asm SOURCE.s32 > PROGRAM.c32n")
		fmt.eprintln("  cons32-native disasm PROGRAM.c32n")
		os.exit(2)
	}
	if !process_file(os.args[1], os.args[2]) {
		os.exit(1)
	}
}

process_file :: proc(mode, path: string) -> bool {
	file, err := os.open(path)
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
		return false
	}
	defer os.close(file)

	max_input := MAX_SOURCE_BYTES if mode == "asm" else native.MAX_IMAGE_BYTES
	input, allocation_error := make([]byte, max_input + 1)
	if allocation_error != nil {
		fmt.eprintln("Could not allocate the input buffer")
		return false
	}
	defer delete(input)

	count, read_error := os.read_full(file, input)
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return false
	}
	if count > max_input {
		fmt.eprintfln("%s: input exceeds %d bytes", path, max_input)
		return false
	}
	if mode == "disasm" {
		return disassemble_file(path, input[:count])
	}

	output, output_error := make([]byte, native.MAX_IMAGE_BYTES)
	if output_error != nil {
		fmt.eprintln("Could not allocate the output image")
		return false
	}
	defer delete(output)
	size, diagnostic := assemble(string(input[:count]), output)
	if diagnostic.message != "" {
		fmt.eprintfln("%s:%d: %s", path, diagnostic.line, diagnostic.message)
		return false
	}
	return write_output(output[:size])
}

disassemble_file :: proc(path: string, image: []byte) -> bool {
	code, version := native.unpack(image)
	switch version {
	case 1:
		offset, error := native.validate(code)
		if error != .Valid {
			fmt.eprintfln("%s: Invalid native code at byte %08X (%v)", path, offset, error)
			return false
		}
	case 2, 3:
		if native.validate_v2(code) != .Valid {
			fmt.eprintfln("%s: Invalid C32N v%d image size", path, version)
			return false
		}
		if !write_output(transmute([]byte)string(".version 2\n" if version == 2 else ".version 3\n")) {
			return false
		}
	case:
		fmt.eprintfln("%s: Invalid C32N header", path)
		return false
	}

	pc := 0
	for pc < len(code) {
		buffer: [64]byte
		line, size := disassemble_at(code, pc, version, buffer[:])
		if !write_output(transmute([]byte)line) {
			return false
		}
		pc += size
	}
	return true
}

// Renders the instruction at pc so that assembling it reproduces the words. In a v2 or v3 image
// a word that is no instruction, or an instruction whose operand cannot be written in source,
// prints as .word.
disassemble_at :: proc(code: []byte, pc, version: int, buffer: []byte) -> (string, int) {
	last := native.LAST_V1_OPCODE
	switch version {
	case 2:
		last = native.LAST_V2_OPCODE
	case 3:
		last = native.Opcode.SETTVEC
	}
	instruction, error := native.decode(code, pc, last)
	if error == .Valid && instruction.size == 8 && native.operand_kind(instruction.op) == .Context {
		if instruction.operand <= 7 {
			return fmt.bprintf(buffer, "%v %d ; %08X\n", instruction.op, instruction.operand, pc), 8
		}
		error = .Opcode
	}
	switch {
	case error != .Valid:
		return fmt.bprintf(buffer, ".word 0x%08X ; %08X\n", native.word_at(code, pc), pc), 4
	case instruction.size == 8:
		return fmt.bprintf(buffer, "%v 0x%08X ; %08X\n", instruction.op, instruction.operand, pc), 8
	}
	return fmt.bprintf(buffer, "%v ; %08X\n", instruction.op, pc), 4
}

write_output :: proc(data: []byte) -> bool {
	if _, err := os.write(os.stdout, data); err != nil {
		fmt.eprintfln("Could not write output: %s", os.error_string(err))
		return false
	}
	return true
}
