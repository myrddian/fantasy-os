/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"

// Builds the files older hosts wrote, for the tests of the legacy reader.

// The end of ROM in a v12 to v15 file of a machine with the default 16 MiB of RAM.
@(private)
LEGACY_ROM_END :: LEGACY_CPU_START + 8 * V15_CPU_WORDS + cpu.RAM_BYTES + cpu.ROM_BYTES

// Cuts the v19 image of a V1 machine with 16 MiB of RAM down to the file a host of the given
// version, 12 to 18, wrote for it: the header and R, the leading words of the CPU block that the
// version had, RAM, ROM and the first device_bytes bytes of the payload. The caller deletes it.
@(private)
legacy_snapshot_fixture :: proc(snapshot: []byte, version: u8, device_bytes: int) -> []byte {
	block_bytes := 8 * snapshot_cpu_word_count(version)
	body_bytes := cpu.RAM_BYTES + cpu.ROM_BYTES + device_bytes
	legacy := make([]byte, LEGACY_CPU_START + block_bytes + body_bytes)
	copy(legacy[:LEGACY_CPU_START], snapshot[:LEGACY_CPU_START])
	copy(legacy[LEGACY_CPU_START:][:block_bytes], snapshot[SNAPSHOT_CPU_START:])
	copy(legacy[LEGACY_CPU_START + block_bytes:], snapshot[SNAPSHOT_CPU_END:][:body_bytes])
	legacy[4] = version
	return legacy
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
