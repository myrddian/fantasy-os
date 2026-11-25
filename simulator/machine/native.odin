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

// The top of the data stack: the on-chip entry when one is buffered, otherwise the word at
// DSP when the stack is not empty in RAM.
native_tos :: proc(machine: ^Machine) -> (u32, bool) {
	state := machine.cpu_state
	if observe(state, .Buffered) >= 1 {
		return observe(state, .TOS), true
	}
	dsp := observe(state, .DSP)
	if dsp < observe(state, .DS_Base) {
		return peek_ram_word(machine, dsp)
	}
	return 0, false
}
