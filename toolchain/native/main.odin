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
	case 2, 3, 4, 5, native.VERSION_V5_1:
		if native.validate_v2(code) != .Valid {
			fmt.eprintfln("%s: Invalid C32N v%s image size", path, native.version_name(version))
			return false
		}
		directive := fmt.tprintf(".version %s\n", native.version_name(version))
		if !write_output(transmute([]byte)directive) {
			return false
		}
	case:
		fmt.eprintfln("%s: Invalid C32N header", path)
		return false
	}

	pc := 0
	for pc < len(code) {
		buffer: [64]byte
		line, size := native.disassemble(code, pc, version, buffer[:])
		if line == "" {
			fmt.eprintfln("%s: Truncated native code at byte %08X", path, pc)
			return false
		}
		if !write_output(transmute([]byte)line) {
			return false
		}
		pc += size
	}
	return true
}

write_output :: proc(data: []byte) -> bool {
	if _, err := os.write(os.stdout, data); err != nil {
		fmt.eprintfln("Could not write output: %s", os.error_string(err))
		return false
	}
	return true
}
