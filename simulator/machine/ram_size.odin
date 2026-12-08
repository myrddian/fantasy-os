/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

// RAM size at run time (spec/bus/memory-v5.md): whole MiB from 16 MiB to 256 MiB.

RAM_MIB_MIN :: cpu.RAM_BYTES / cpu.RAM_UNIT_BYTES
RAM_MIB_MAX :: cpu.RAM_MAX_BYTES / cpu.RAM_UNIT_BYTES

ram_size_valid :: proc(ram_bytes: u32) -> bool {
	return cpu.RAM_BYTES <= ram_bytes && ram_bytes <= cpu.RAM_MAX_BYTES && ram_bytes % cpu.RAM_UNIT_BYTES == 0
}

// Parses the value of a host's --ram-mib option, a decimal count of MiB from 16 to 256, and
// returns the size in bytes.
parse_ram_mib :: proc(arg: string) -> (ram_bytes: u32, ok: bool) {
	mib: u32
	for digit in arg {
		if digit < '0' || digit > '9' {
			return 0, false
		}
		mib = mib * 10 + u32(digit - '0')
		if mib > RAM_MIB_MAX {
			return 0, false
		}
	}
	if arg == "" || mib < RAM_MIB_MIN {
		return 0, false
	}
	return mib * cpu.RAM_UNIT_BYTES, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
