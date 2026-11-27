package machine

import "core:mem"
import "cons32:microcode"
import "cons32:native"

// The native microcode images (spec/abi/c-odin-v7.md, "Native images"): the v1 image
// initializes the v1 memory layout, the v2 image the v2 layout and ISA v2, and the v3 image the
// v2 layout and ISA v3 (spec/isa/native-v3.md). They are built from shared sources, so the C32N
// header version alone selects the image.
NATIVE_MICROCODE :: #load("../../build/native-stack.c32u", []byte)
NATIVE_MICROCODE_V2 :: #load("../../build/native-stack-v2.c32u", []byte)
NATIVE_MICROCODE_V3 :: #load("../../build/native-stack-v3.c32u", []byte)

load_native :: proc(machine: ^Machine, image: []byte) -> bool {
	code, version := native.unpack(image)
	microprogram: []byte
	switch version {
	case 1:
		if _, error := native.validate(code); error != .Valid {
			return false
		}
		microprogram = NATIVE_MICROCODE
	case 2, 3:
		if native.validate_v2(code) != .Valid {
			return false
		}
		microprogram = NATIVE_MICROCODE_V2 if version == 2 else NATIVE_MICROCODE_V3
	case:
		return false
	}
	program, parsed := microcode.read_image(microprogram)
	if !parsed || !load_program(machine, &program) {
		return false
	}

	mem.zero_slice(machine.ram)
	copy(machine.ram, code)
	machine.version = version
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
