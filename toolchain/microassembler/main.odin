package microassembler

import "core:fmt"
import "core:os"
import "cons32:microcode"

main :: proc() {
	extended := len(os.args) == 3 && os.args[1] == "--profile=5.1"
	if len(os.args) != 2 && !extended {
		fmt.eprintln("Usage: cons32-microasm [--profile=5.1] SOURCE.uasm > PROGRAM.c32u")
		os.exit(2)
	}
	if !assemble_file(os.args[len(os.args) - 1], extended) {
		os.exit(1)
	}
}

assemble_file :: proc(path: string, extended := false) -> bool {
	program, diagnostic := assemble_path(path, extended)
	if diagnostic.message != "" {
		if diagnostic.line == 0 {
			fmt.eprintln(diagnostic.message)
		} else {
			fmt.eprintfln("%s:%d: %s", diagnostic.file, diagnostic.line, diagnostic.message)
		}
		return false
	}
	data := microcode.image_bytes(&program)
	if _, write_error := os.write(os.stdout, data[:]); write_error != nil {
		fmt.eprintfln("Could not write image: %s", os.error_string(write_error))
		return false
	}
	return true
}
