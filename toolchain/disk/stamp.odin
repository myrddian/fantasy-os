/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"

COUNTER_OFFSET :: 32

change_counter :: proc(disk: Disk) -> u32 {
	value, _ := endian.get_u32(disk.data[COUNTER_OFFSET:][:4], .Little)
	return value
}

// take_stamp advances the disk change counter, writes it to the boot block and returns the new
// value for the entry that the operation changes. A v1 disk has no counter and returns 0. The
// counter does not wrap: when it is exhausted the operation fails.
take_stamp :: proc(disk: Disk) -> (stamp: int, message: string) {
	if disk.version == VERSION_1 {
		return 0, ""
	}
	value := change_counter(disk)
	if value == max(u32) {
		return 0, "the disk change counter is exhausted"
	}
	endian.put_u32(disk.data[COUNTER_OFFSET:][:4], .Little, value + 1)
	return int(value + 1), ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
