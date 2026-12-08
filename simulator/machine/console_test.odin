/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"

@(test)
cp437_table_is_bijective :: proc(t: ^testing.T) {
	for cell in 1 ..< 256 {
		character := cp437_rune(u8(cell))
		for other in 1 ..< cell {
			testing.expectf(t, cp437_rune(u8(other)) != character, "cells %02X and %02X agree", other, cell)
		}
	}
	testing.expect_value(t, cp437_rune(0), ' ')
	testing.expect_value(t, cp437_rune(0x01), '☺')
	testing.expect_value(t, cp437_rune(0x7F), '⌂')
	testing.expect_value(t, cp437_rune(0xE1), 'ß')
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
	// Payload words 32 on hold the FIFO slots in arrival order, as unchanged code points.
	for expected, slot in ([?]u32{'H', 'i', ' ', 0x263A, 0x20AC}) {
		testing.expect_value(t, read_register(&system, 32 + slot), CHARACTER_EVENT | expected)
	}
}

@(test)
push_key_adds_enter_and_backspace_characters :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	push_key(&system, SCANCODE_RETURN, true)
	push_key(&system, SCANCODE_RETURN, false)
	push_key(&system, 4, true) // A: a key event only, its text comes as SDL text input
	push_key(&system, SCANCODE_BACKSPACE, true)
	push_key(&system, SCANCODE_KP_ENTER, true)
	expected := [?]u32 {
		KEY_EVENT | KEY_PRESSED | 40,
		CHARACTER_EVENT | 0x0A,
		KEY_EVENT | 40,
		KEY_EVENT | KEY_PRESSED | 4,
		KEY_EVENT | KEY_PRESSED | 42,
		CHARACTER_EVENT | 0x08,
		KEY_EVENT | KEY_PRESSED | 88,
		CHARACTER_EVENT | 0x0A,
	}
	testing.expect_value(t, input_free(&system), INPUT_CAPACITY - len(expected))
	for word, slot in expected {
		testing.expect_value(t, read_register(&system, 32 + slot), word)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
