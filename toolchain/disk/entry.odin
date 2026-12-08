/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"
import "core:fmt"

DELETED :: 0xE5
ATTRIBUTE_DIRECTORY :: 0x01

Entry :: struct {
	name:    Name,
	is_dir:  bool,
	stamp:   int,
	cluster: int,
	size:    int,
}

// Slot is the byte offset of a directory entry in the image.
Slot :: distinct int

entry_bytes :: proc(disk: Disk) -> int {
	return 32 if disk.version == VERSION_1 else 64
}

entries_per_sector :: proc(disk: Disk) -> int {
	return SECTOR_BYTES / entry_bytes(disk)
}

root_entries :: proc(disk: Disk) -> int {
	return disk.geometry.root_sectors * entries_per_sector(disk)
}

format_name :: proc(entry: Entry) -> string {
	if entry.is_dir {
		return fmt.tprintf("%s/", name_string(entry.name))
	}
	return name_string(entry.name)
}

decode_entry :: proc(disk: Disk, slot: Slot) -> Entry {
	raw := disk.data[int(slot):][:entry_bytes(disk)]
	entry := Entry{name = name_from_raw(disk.version, raw)}
	if disk.version == VERSION_1 {
		cluster, _ := endian.get_u16(raw[26:28], .Little)
		size, _ := endian.get_u32(raw[28:32], .Little)
		entry.is_dir = raw[11] & ATTRIBUTE_DIRECTORY != 0
		entry.cluster, entry.size = int(cluster), int(size)
		return entry
	}
	stamp, _ := endian.get_u32(raw[44:48], .Little)
	cluster, _ := endian.get_u32(raw[48:52], .Little)
	size, _ := endian.get_u32(raw[52:56], .Little)
	entry.is_dir = raw[40] & ATTRIBUTE_DIRECTORY != 0
	entry.stamp, entry.cluster, entry.size = int(stamp), int(cluster), int(size)
	return entry
}

encode_entry :: proc(disk: Disk, slot: Slot, entry: Entry) {
	raw := disk.data[int(slot):][:entry_bytes(disk)]
	for &value in raw {
		value = 0
	}
	name_to_raw(disk.version, entry.name, raw)
	attributes: byte = ATTRIBUTE_DIRECTORY if entry.is_dir else 0
	if disk.version == VERSION_1 {
		raw[11] = attributes
		endian.put_u16(raw[26:28], .Little, u16(entry.cluster))
		endian.put_u32(raw[28:32], .Little, u32(entry.size))
		return
	}
	raw[40] = attributes
	endian.put_u32(raw[44:48], .Little, u32(entry.stamp))
	endian.put_u32(raw[48:52], .Little, u32(entry.cluster))
	endian.put_u32(raw[52:56], .Little, u32(entry.size))
}

// store_entry stamps an entry and writes it to a slot, as the last step of an operation.
store_entry :: proc(disk: Disk, slot: Slot, entry: Entry) -> string {
	stamped := entry
	message: string
	stamped.stamp, message = take_stamp(disk)
	if message != "" {
		return message
	}
	encode_entry(disk, slot, stamped)
	return ""
}

mark_deleted :: proc(disk: Disk, slot: Slot) {
	disk.data[int(slot)] = DELETED
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
