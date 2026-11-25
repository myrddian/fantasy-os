package machine

import "core:mem"
import "cons32:microcode"
import "cons32:native"

NATIVE_MICROCODE :: #load("../../build/native-stack.c32u", []byte)

load_native :: proc(machine: ^Machine, image: []byte) -> bool {
	code, header_ok := native.unpack(image)
	if !header_ok {
		return false
	}
	_, error := native.validate(code)
	if error != .Valid {
		return false
	}
	program, parsed := microcode.read_image(NATIVE_MICROCODE)
	if !parsed || !load_program(machine, &program) {
		return false
	}

	mem.zero_slice(machine.ram)
	copy(machine.ram, code)
	return true
}

peek_ram_word :: proc(machine: ^Machine, address: u32) -> (u32, bool) {
	if address % 4 != 0 || address > u32(len(machine.ram) - 4) {
		return 0, false
	}
	return native.word_at(machine.ram, int(address)), true
}
