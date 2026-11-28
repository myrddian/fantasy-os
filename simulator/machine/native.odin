package machine

import "core:fmt"
import "core:mem"
import "cons32:microcode"
import "cons32:native"
import cpu "cons32:simulator/bindings"

// The native microcode images (spec/abi/c-odin-v7.md, "Native images"): the v1 image
// initializes the v1 memory layout, the v2 image the v2 layout and ISA v2, the v3 image the
// v2 layout and ISA v3, the v4 image the layout of the RAM size, and v5 the v4 layout plus
// pair-context operations. The v5.1 profile selects the block microcode.
NATIVE_MICROCODE :: #load("../../build/native-stack.c32u", []byte)
NATIVE_MICROCODE_V2 :: #load("../../build/native-stack-v2.c32u", []byte)
NATIVE_MICROCODE_V3 :: #load("../../build/native-stack-v3.c32u", []byte)
NATIVE_MICROCODE_V4 :: #load("../../build/native-stack-v4.c32u", []byte)
NATIVE_MICROCODE_V5 :: #load("../../build/native-stack-v5.c32u", []byte)
NATIVE_MICROCODE_V5_1 :: #load("../../build/native-stack-v5.1.c32u", []byte)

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
	case 4, 5, native.VERSION_V5_1:
		if native.validate_v4(code, v4_code_limit(machine)) != .Valid {
			return false
		}
		switch version {
		case 4:
			microprogram = NATIVE_MICROCODE_V4
		case 5:
			microprogram = NATIVE_MICROCODE_V5
		case native.VERSION_V5_1:
			microprogram = NATIVE_MICROCODE_V5_1
		}
	case:
		return false
	}
	extended := version == native.VERSION_V5_1
	program, parsed := microcode.read_image(microprogram, extended)
	profile: u32 = cpu.BUS_PROFILE_V5_1 if extended else cpu.BUS_PROFILE_LEGACY
	if !parsed || !load_program(machine, &program, profile) {
		return false
	}

	mem.zero_slice(machine.ram)
	copy(machine.ram, code)
	machine.version = version
	return true
}

// A RAM-sized image loads at 0 and ends at or below T - 2 MiB.
@(private = "file")
v4_code_limit :: proc(machine: ^Machine) -> int {
	return int(machine.ram_bytes) - native.V4_STACK_BYTES
}

// The size of the largest native image any machine can load, a v4 image for the largest RAM. A
// host reads one byte more, so that a file of any loadable size is read whole and a larger one
// is told apart.
NATIVE_IMAGE_CAPACITY :: native.HEADER_BYTES + cpu.RAM_MAX_BYTES - native.V4_STACK_BYTES
#assert(NATIVE_IMAGE_CAPACITY >= native.MAX_IMAGE_BYTES)

// Why load_native rejects image, for a host's message. A RAM-sized image too large for the RAM names
// both sizes. The text is in the temporary allocator.
native_load_error :: proc(machine: ^Machine, image: []byte) -> string {
	code, version := native.unpack(image)
	if (version != 4 && version != 5 && version != native.VERSION_V5_1) || len(code) <= v4_code_limit(machine) {
		return "invalid CONS-32 native image"
	}
	more := "more than " if len(image) > NATIVE_IMAGE_CAPACITY else ""
	return fmt.tprintf(
		"the C32N v%s image holds %s%d bytes but %d MiB of RAM leaves %d bytes below the stacks",
		native.version_name(version),
		more,
		min(len(code), NATIVE_IMAGE_CAPACITY - native.HEADER_BYTES),
		machine.ram_bytes / (1 << 20),
		v4_code_limit(machine),
	)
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
