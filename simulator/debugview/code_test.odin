package debugview

import "core:testing"
import "cons32:simulator/machine"

// Disassembly with marks (code.odin) on the calls fixture, a bare image with no symbols.

@(test)
code_marks_the_pc_breakpoints_and_data :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	testing.expect_value(t, step(&v, 2), Stop.None)
	testing.expect(t, set_breakpoint(&v, 0x14))
	lines := code(&v, 0, 10)
	expected := [?]struct {
		address: u32,
		text:    string,
	}{
		{0x00, "LIT 0x00000003"},
		{0x08, "CALL 0x00000014"},
		{0x10, "HALT"},
		{0x14, "DUP"},
		{0x18, "JZ 0x00000034"},
		{0x20, "LIT 0x00000001"},
		{0x28, "SUB"},
		{0x2C, "CALL 0x00000014"},
		{0x34, "RET"},
		{0x38, ".word 0xDEADBEEF"},
	}
	if !testing.expect_value(t, len(lines), len(expected)) {
		return
	}
	for line, index in lines {
		testing.expect_value(t, line.address, expected[index].address)
		testing.expect_value(t, line.text, expected[index].text)
		testing.expect_value(t, line.symbol, "")
		testing.expect_value(t, line.current, line.address == 0x08)
		testing.expect_value(t, line.breakpoint, line.address == 0x14)
	}
	testing.expect(t, len(lines[1].words) == 2 && lines[1].words[0] == 0x10 && lines[1].words[1] == 0x14)
	testing.expect(t, len(lines[2].words) == 1 && lines[2].words[0] == 0)
	data := lines[9]
	testing.expect(t, !data.instruction.valid && len(data.words) == 1 && data.words[0] == 0xDEADBEEF)
	testing.expect_value(t, data.instruction.mnemonic, ".word")
}

@(test)
code_at_the_edges_of_ram :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	// A misaligned address starts at its word. The last word of RAM is the last line, and a LIT
	// there has no operand word, so it shows as data.
	testing.expect_value(t, code(&v, 0x15, 1)[0].address, 0x14)
	testing.expect_value(t, write_word(&v, 0x00FFFFFC, 1), machine.Debug_Error.None)
	lines := code(&v, 0x00FFFFF8, 4)
	if testing.expect_value(t, len(lines), 2) {
		testing.expect_value(t, lines[0].text, "HALT")
		testing.expect_value(t, lines[1].text, ".word 0x00000001")
	}
	testing.expect_value(t, len(code(&v, 0x01000000, 4)), 0)
	testing.expect_value(t, len(code(&v, 0xF0000000, 4)), 0)
	testing.expect_value(t, len(code(&v, 0, 0)), 0)
}
