/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"

MAX_NESTING :: 64

// upgrade_image rebuilds a v1 or v2 image as a v3 image in a new disk (spec/disk/fat-v3.md). The
// result equals a freshly formatted v3 image into which every file and directory is created in
// depth-first walk order, each directory entry before its contents and the entries of a directory
// in slot order. Deleted slots are dropped, and clusters are allocated afresh. From v1 the counter
// ends at the number of entries, so the stamps are 1, 2, ... in walk order. From v2 each entry then
// gets its old stamp back and the counter its old value.
upgrade_image :: proc(old: Disk) -> (upgraded: Disk, message: string) {
	upgraded = new_disk(IMAGE_BYTES, VERSION_3)
	format_image(upgraded)
	message = copy_directory(old, 0, upgraded, 0, 0)
	if message != "" {
		delete(upgraded.data)
		return {}, message
	}
	if old.version == VERSION_2 {
		copy(upgraded.data[COUNTER_OFFSET:][:4], old.data[COUNTER_OFFSET:][:4])
	}
	return upgraded, ""
}

copy_directory :: proc(old: Disk, from: Directory, upgraded: Disk, into: Directory, depth: int) -> string {
	if depth > MAX_NESTING {
		return "directories are nested too deeply"
	}
	live, message := live_entries(old, from)
	if message != "" {
		return message
	}
	// A new directory holds its copies in creation order, after the dot entries of a subdirectory.
	index := 0 if into == 0 else 2
	for slot in live {
		entry := decode_entry(old, slot)
		if is_dot_entry(entry.name) {
			continue
		}
		if _, valid := parse_name(VERSION_3, name_string(entry.name)); !valid {
			return fmt.tprintf("%s: name is not valid in FAT v3", name_string(entry.name))
		}
		if entry.is_dir {
			message = copy_subdirectory(old, entry, upgraded, into, depth)
		} else {
			message = copy_file(old, entry, upgraded, into)
		}
		if message == "" && old.version == VERSION_2 {
			message = restore_stamp(upgraded, into, index, entry.stamp)
		}
		if message != "" {
			return message
		}
		index += 1
	}
	return ""
}

// restore_stamp gives the entry at a slot index of a directory the stamp of the entry it copies.
restore_stamp :: proc(upgraded: Disk, dir: Directory, index, stamp: int) -> string {
	slots, message := slots_of(upgraded, dir)
	if message != "" {
		return message
	}
	entry := decode_entry(upgraded, slots[index])
	entry.stamp = stamp
	encode_entry(upgraded, slots[index], entry)
	return ""
}

copy_subdirectory :: proc(old: Disk, entry: Entry, upgraded: Disk, into: Directory, depth: int) -> string {
	if entry.cluster < data_start(old) {
		return fmt.tprintf("%s: corrupt directory entry with first cluster %d", format_name(entry), entry.cluster)
	}
	cluster, message := create_directory(upgraded, into, entry.name)
	if message != "" {
		return message
	}
	return copy_directory(old, Directory(entry.cluster), upgraded, Directory(cluster), depth + 1)
}

copy_file :: proc(old: Disk, entry: Entry, upgraded: Disk, into: Directory) -> string {
	data, message := read_chain(old, entry.cluster, entry.size)
	if message != "" {
		return message
	}
	return create_file(upgraded, into, entry.name, data, name_string(entry.name))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
