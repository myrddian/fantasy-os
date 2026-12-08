/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

// Returns the character and attribute of the text cell (x, y), or zeros outside the grid.
text_cell :: proc(machine: ^Machine, x, y: int) -> (char: u8, attribute: u8) {
	if x < 0 || x >= cpu.TEXT_COLUMNS || y < 0 || y >= cpu.TEXT_ROWS {
		return 0, 0
	}
	offset := cpu.TEXT_OFFSET + 2 * (cpu.TEXT_COLUMNS * y + x)
	return machine.devices[offset], machine.devices[offset + 1]
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
