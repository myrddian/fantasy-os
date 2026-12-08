/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"

// check_room decides, before the first write of an operation, whether it can succeed: the free
// clusters must cover the data clusters plus one more when adding an entry needs a directory to
// grow, a full root fails, and the change counter must have a stamp left. The caller passes
// dir only when the operation adds an entry to it.
check_room :: proc(disk: Disk, dir: Directory, adds_entry: bool, clusters: int, path: string) -> string {
	needed := clusters
	if adds_entry {
		slots, message := slots_of(disk, dir)
		if message != "" {
			return message
		}
		full := true
		for slot in slots {
			if disk.data[int(slot)] == 0 || disk.data[int(slot)] == DELETED {
				full = false
				break
			}
		}
		if full && dir == 0 {
			return "the root directory is full"
		}
		if full {
			needed += 1
		}
	}
	if free_cluster_count(disk) < needed {
		return fmt.tprintf("%s: not enough space on the disk", path)
	}
	if disk.version != VERSION_1 && change_counter(disk) == max(u32) {
		return "the disk change counter is exhausted"
	}
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
