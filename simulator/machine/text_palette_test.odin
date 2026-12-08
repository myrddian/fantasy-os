/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

palette_rgb :: proc(machine: ^Machine, index: int) -> [3]u8 {
	entry := machine.devices[cpu.PALETTE_OFFSET + 4 * index:][:4]
	return {entry[2], entry[1], entry[0]}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
