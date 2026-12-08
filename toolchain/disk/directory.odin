/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

// Directory 0 is the root, otherwise the first cluster of a subdirectory.
Directory :: distinct int

// slots_of lists every entry slot of a directory in order. The result uses the temporary allocator.
slots_of :: proc(disk: Disk, dir: Directory) -> (slots: [dynamic]Slot, message: string) {
	slots = make([dynamic]Slot, context.temp_allocator)
	if dir == 0 {
		root := SECTOR_BYTES * disk.geometry.root_start
		for index in 0 ..< root_entries(disk) {
			append(&slots, Slot(root + entry_bytes(disk) * index))
		}
		return slots, ""
	}
	chain, chain_message := chain_of(disk, int(dir))
	if chain_message != "" {
		return nil, chain_message
	}
	for cluster in chain {
		for index in 0 ..< entries_per_sector(disk) {
			append(&slots, Slot(SECTOR_BYTES * cluster + entry_bytes(disk) * index))
		}
	}
	return slots, ""
}

// live_entries lists the slots of the live entries of a directory, stopping at the end marker.
live_entries :: proc(disk: Disk, dir: Directory) -> (live: [dynamic]Slot, message: string) {
	slots, slots_message := slots_of(disk, dir)
	if slots_message != "" {
		return nil, slots_message
	}
	live = make([dynamic]Slot, context.temp_allocator)
	for slot in slots {
		first := disk.data[int(slot)]
		if first == 0 {
			break
		}
		if first != DELETED {
			append(&live, slot)
		}
	}
	return live, ""
}

find_entry :: proc(disk: Disk, dir: Directory, name: Name) -> (slot: Slot, found: bool, message: string) {
	live, live_message := live_entries(disk, dir)
	if live_message != "" {
		return 0, false, live_message
	}
	for candidate in live {
		if name_equal(decode_entry(disk, candidate).name, name) {
			return candidate, true, ""
		}
	}
	return 0, false, ""
}

// add_entry stores the entry in the lowest free slot, extending a subdirectory by one cluster when it is full.
add_entry :: proc(disk: Disk, dir: Directory, entry: Entry) -> string {
	slots, message := slots_of(disk, dir)
	if message != "" {
		return message
	}
	for slot in slots {
		first := disk.data[int(slot)]
		if first == 0 || first == DELETED {
			return store_entry(disk, slot, entry)
		}
	}
	if dir == 0 {
		return "the root directory is full"
	}
	added, ok := allocate_chain(disk, 1)
	if !ok {
		return "not enough space to extend the directory"
	}
	chain, _ := chain_of(disk, int(dir))
	table_set(disk, chain[len(chain) - 1], u16(added[0]))
	write_chain(disk, added, nil)
	return store_entry(disk, Slot(SECTOR_BYTES * added[0]), entry)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
