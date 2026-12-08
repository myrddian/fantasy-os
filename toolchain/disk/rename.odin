/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"
import "core:fmt"
import "core:strings"

// The kernel's path limits (spec/abi/kernel-v1.md): at most 16 names at any point of a path's
// resolution, and at most 255 bytes in its canonical form. The tool enforces them only on
// rename, so that a rename never makes entries the kernel cannot reach.
PATH_DEPTH :: 16
PATH_BYTES :: 255

// command_rename moves an entry to a new name, in the same directory or another
// (spec/disk/fat-v2.md#rename). Every check comes first. Then the new entry is added, which may
// grow its directory and takes the stamp, the old entry is marked deleted, and a moved
// directory's .. is pointed at its new parent last. A rename onto the entry's own slot, which
// changes only the case, rewrites the entry in place.
command_rename :: proc(disk: Disk, from, to: string) -> string {
	from_names, to_names, message := rename_paths(disk, from, to)
	if message != "" {
		return message
	}
	slot: Slot
	if slot, _, message = locate(disk, from); message != "" {
		return message
	}
	entry := decode_entry(disk, slot)
	if entry.is_dir {
		if _, message = chain_of(disk, entry.cluster); message != "" {
			return fmt.tprintf("%s: %s", from, message)
		}
	}
	if entry.is_dir && lies_inside(to_names[:], from_names[:]) {
		return fmt.tprintf("%s: cannot move a directory into itself", to)
	}
	parent: Directory
	if parent, message = open_directory(disk, to_names[:len(to_names) - 1]); message != "" {
		return message
	}
	name := to_names[len(to_names) - 1]
	existing, exists, find_message := find_entry(disk, parent, name)
	if find_message != "" {
		return find_message
	}
	if exists && existing != slot {
		return fmt.tprintf("%s: already exists", to)
	}
	moved := entry
	moved.name = name
	if exists {
		if message = check_room(disk, parent, false, 0, to); message != "" {
			return message
		}
		return store_entry(disk, slot, moved)
	}
	if entry.is_dir {
		if message = check_moved_subtree(disk, entry, to_names[:], to); message != "" {
			return message
		}
	}
	if message = check_room(disk, parent, true, 0, to); message != "" {
		return message
	}
	return move_entry(disk, slot, moved, parent)
}

// rename_paths resolves FROM, which is not the root, and TO, which can name a new entry, and checks
// both against the path limits.
rename_paths :: proc(disk: Disk, from, to: string) -> (from_names, to_names: [dynamic]Name, message: string) {
	if from_names, message = parse_path(disk.version, from); message != "" {
		return
	}
	if len(from_names) == 0 {
		message = "cannot rename the root directory"
		return
	}
	if message = creatable_name(to); message != "" {
		return
	}
	if to_names, message = parse_path(disk.version, to); message != "" {
		return
	}
	for path in ([]string{from, to}) {
		if !within_limits(path) {
			message = fmt.tprintf("%s: path too long", path)
			return
		}
	}
	return
}

// move_entry adds the moved entry to its new directory, deletes the old one and, for a directory,
// points its .. at the new parent.
move_entry :: proc(disk: Disk, slot: Slot, moved: Entry, parent: Directory) -> string {
	if message := add_entry(disk, parent, moved); message != "" {
		return message
	}
	mark_deleted(disk, slot)
	if moved.is_dir {
		dot_dot := SECTOR_BYTES * moved.cluster + entry_bytes(disk)
		endian.put_u32(disk.data[dot_dot + 48:][:4], .Little, u32(parent))
	}
	return ""
}

// check_moved_subtree checks that every entry below a moved directory stays within the path limits.
check_moved_subtree :: proc(disk: Disk, entry: Entry, to_names: []Name, to: string) -> string {
	names_left, bytes_left := PATH_DEPTH - len(to_names), PATH_BYTES - path_bytes(to_names)
	fits, message := subtree_fits(disk, Directory(entry.cluster), names_left, bytes_left)
	if message == "" && !fits {
		message = fmt.tprintf("%s: path too long for the entries below it", to)
	}
	return message
}

// lies_inside tells whether the path names lie strictly below the directory names.
lies_inside :: proc(names, dir: []Name) -> bool {
	if len(names) <= len(dir) {
		return false
	}
	for name, index in dir {
		if !name_equal(names[index], name) {
			return false
		}
	}
	return true
}

// within_limits checks an absolute path as the kernel resolves it: no more than PATH_DEPTH names at
// any point, and a canonical form of at most PATH_BYTES bytes.
within_limits :: proc(path: string) -> bool {
	lengths := make([dynamic]int, context.temp_allocator)
	for part in strings.split(path[1:], "/", context.temp_allocator) {
		switch part {
		case "", ".":
		case "..":
			if len(lengths) > 0 {
				pop(&lengths)
			}
		case:
			if len(lengths) == PATH_DEPTH {
				return false
			}
			append(&lengths, len(part))
		}
	}
	bytes := 0
	for length in lengths {
		bytes += 1 + length
	}
	return bytes <= PATH_BYTES
}

// path_bytes is the length of the canonical form of a path of names that is not the root.
path_bytes :: proc(names: []Name) -> int {
	bytes := 0
	for name in names {
		bytes += 1 + name.length
	}
	return bytes
}

// subtree_fits tells whether every entry below dir fits once dir's path leaves names_left more
// names and bytes_left more bytes. It stops at the first entry that does not, so it never walks
// deeper than names_left, and a corrupt directory on the way is an error.
subtree_fits :: proc(disk: Disk, dir: Directory, names_left, bytes_left: int) -> (fits: bool, message: string) {
	live: [dynamic]Slot
	if live, message = live_entries(disk, dir); message != "" {
		return false, message
	}
	for slot in live {
		entry := decode_entry(disk, slot)
		if is_dot_entry(entry.name) {
			continue
		}
		bytes := 1 + entry.name.length
		if names_left == 0 || bytes > bytes_left {
			return false, ""
		}
		if entry.is_dir {
			below := Directory(entry.cluster)
			fits, message = subtree_fits(disk, below, names_left - 1, bytes_left - bytes)
			if !fits || message != "" {
				return fits, message
			}
		}
	}
	return true, ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
