package microassembler

import "core:testing"
import "cons32:microcode"

@(test)
profile_gates_context_and_dispatch_replacement :: proc(t: ^testing.T) {
	source := ".dispatch 4 original\noriginal: HALT\n.redispatch 4 updated\n" +
		"updated: PASS_M A18 CTX FLAGS\nPASS_M A14 TOS -> CTX POP NATIVE"
	_, legacy_error := assemble(source)
	testing.expect(t, legacy_error.message != "")
	program, diagnostic := assemble(source, extended = true)
	testing.expect_value(t, diagnostic.message, "")
	testing.expect_value(t, program.dispatch[4], 1)
	testing.expect_value(t, program.control[1], 0x0000020978000400)
	testing.expect_value(t, program.control[2], 0x400002074E1D8000)
	image := microcode.image_bytes(&program)
	_, legacy := microcode.read_image(image[:])
	_, extended := microcode.read_image(image[:], true)
	testing.expect(t, !legacy && extended)

	for text in ([?]string{
		".redispatch 4 0\nHALT",
		"PASS_L A18 CTX FLAGS",
		"PASS_M A18 CTX STOREB",
		"PASS_M A18 ZERO -> CTX",
		"PASS_M A11 CTX -> CTX",
		"PASS_M A10 CTX",
	}) {
		_, invalid := assemble(text, extended = true)
		testing.expectf(t, invalid.message != "", "accepted %s", text)
	}
}

@(test)
profile_gates_clock_context :: proc(t: ^testing.T) {
	for text in ([?]string{
		"PASS_M A15 CTX -> TOS PUSH NATIVE",
		"PASS_M A16 CTX -> TOS PUSH NATIVE",
		"PASS_M A17 CTX -> TOS PUSH NATIVE",
		"PASS_M A17 TOS -> CTX POP NATIVE",
	}) {
		_, invalid := assemble(text)
		testing.expectf(t, invalid.message != "", "legacy accepted %s", text)
		_, valid := assemble(text, extended = true)
		testing.expect_value(t, valid.message, "")
	}
	for text in ([?]string{
		"PASS_M A15 TOS -> CTX POP NATIVE",
		"PASS_M A16 TOS -> CTX POP NATIVE",
		"PASS_M A20 CTX -> TOS PUSH NATIVE",
	}) {
		_, invalid := assemble(text, extended = true)
		testing.expectf(t, invalid.message != "", "accepted %s", text)
	}
}
