package microassembler

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:microcode"

MAX_SOURCE_BYTES :: 64 * 1024

main :: proc() {
	if len(os.args) != 2 {
		fmt.eprintln("Usage: cons32-microasm SOURCE.uasm > PROGRAM.c32u")
		os.exit(2)
	}
	if !assemble_file(os.args[1]) {
		os.exit(1)
	}
}

assemble_file :: proc(path: string) -> bool {
	file, open_error := os.open(path)
	if open_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(open_error))
		return false
	}
	defer os.close(file)

	source: [MAX_SOURCE_BYTES + 1]byte
	count, read_error := os.read_full(file, source[:])
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return false
	}
	if count > MAX_SOURCE_BYTES {
		fmt.eprintfln("%s: source exceeds %d bytes", path, MAX_SOURCE_BYTES)
		return false
	}

	program, diagnostic := assemble(string(source[:count]))
	if diagnostic.message != "" {
		fmt.eprintfln("%s:%d: %s", path, diagnostic.line, diagnostic.message)
		return false
	}
	data := microcode.image_bytes(&program)
	if _, write_error := os.write(os.stdout, data[:]); write_error != nil {
		fmt.eprintfln("Could not write image: %s", os.error_string(write_error))
		return false
	}
	return true
}
