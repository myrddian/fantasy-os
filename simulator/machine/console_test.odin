package machine

import "core:testing"

@(test)
cp437_round_trip :: proc(t: ^testing.T) {
	for cell in 1 ..< 256 {
		character := cp437_rune(u8(cell))
		testing.expectf(t, cp437_byte(character) == u8(cell), "cell %02X maps back to %02X",
		                cell, cp437_byte(character))
		for other in 1 ..< cell {
			testing.expectf(t, cp437_rune(u8(other)) != character, "cells %02X and %02X agree", other, cell)
		}
	}
	testing.expect_value(t, cp437_rune(0), ' ')
	testing.expect_value(t, cp437_rune(0x01), '☺')
	testing.expect_value(t, cp437_rune(0x7F), '⌂')
	testing.expect_value(t, cp437_rune(0xE1), 'ß')
	testing.expect_value(t, cp437_byte('€'), '?')
	testing.expect_value(t, cp437_byte('\n'), 0x0A)
	testing.expect_value(t, cp437_byte('é'), 0x82)
}

@(test)
type_text_is_all_or_nothing :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	queued, ok := type_text(&system, "Hi ☺€")
	testing.expect(t, ok && queued == 5)
	testing.expect_value(t, input_free(&system), 27)
	long := "0123456789012345678901234567"
	_, rejected := type_text(&system, long)
	testing.expect(t, !rejected)
	testing.expect_value(t, input_free(&system), 27)
	_, exact := type_text(&system, long[:27])
	testing.expect(t, exact && input_free(&system) == 0)
	_, full := type_text(&system, "x")
	testing.expect(t, !full)
	_, empty := type_text(&system, "")
	testing.expect(t, empty)
	// Payload words 32 on hold the FIFO slots in arrival order: H i space ☺ and the unmapped €.
	for expected, slot in ([?]u32{'H', 'i', ' ', 0x01, '?'}) {
		testing.expect_value(t, read_register(&system, 32 + slot), CHARACTER_EVENT | expected)
	}
}
