/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// A line into a sealed draw page gives result 6 (peripherals v11, Line operands), as every v5
// START does, and draws nothing. Requesting a flip seals the draw page until the vertical blank.
@(test)
line_into_a_sealed_draw_page_gives_result_6 :: proc(t: ^testing.T) {
	devices := make([]byte, cpu.DEVICE_BYTES)
	defer delete(devices)
	state := &devices[0]
	cpu.cons32_devices_reset(state, cpu.RAM_BYTES)
	signal_buffered(t, state)
	edges := signal_peek(state, 0x0c8)
	signal_reg(t, state, 0x0ac, 2)
	signal_reg(t, state, 0x0d4, SIGNAL_DRAW)
	signal_reg(t, state, 0x0dc, 0)
	signal_reg(t, state, 0x0e4, 0)
	signal_reg(t, state, 0x104, 3 << 16 | 3)
	signal_reg(t, state, 0x0ec, 9)
	signal_reg(t, state, 0x0c4, 5)
	testing.expect_value(t, signal_peek(state, 0x0c0) >> 4, u32(6))
	testing.expect_value(t, signal_peek(state, 0x0c0) & 1, u32(0))
	testing.expect_value(t, signal_peek(state, 0x0c8), edges)
	testing.expect_value(t, signal_peek(state, 0x0cc), u32(0))
	testing.expect_value(t, cpu.cons32_devices_valid(state), u32(1))

	// After the blank the same line is accepted: 32 + 2 × 4 edges for four drawn pixels.
	signal_ticks(state, SIGNAL_FIRST_VBLANK)
	signal_reg(t, state, 0x0c4, 5)
	testing.expect_value(t, signal_peek(state, 0x0c0) >> 4, u32(0))
	testing.expect_value(t, signal_peek(state, 0x0c8), u32(40))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
