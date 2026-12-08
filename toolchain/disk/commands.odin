/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"
import "core:os"
import "core:strings"

// The commands change the disk in memory. run replaces the image file only when one succeeds.

// locate finds the entry that a path names, with the directory that holds it.
locate :: proc(disk: Disk, path: string) -> (slot: Slot, parent: Directory, message: string) {
	names, parse_message := parse_path(disk.version, path)
	if parse_message != "" {
		return 0, 0, parse_message
	}
	if len(names) == 0 {
		return 0, 0, "the root directory has no entry"
	}
	parent, message = open_directory(disk, names[:len(names) - 1])
	if message != "" {
		return 0, 0, message
	}
	found: bool
	slot, found, message = find_entry(disk, parent, names[len(names) - 1])
	if message == "" && !found {
		message = fmt.tprintf("%s: not found", path)
	}
	return slot, parent, message
}

// new_entry_parent checks that a path can name a new entry and returns its directory and name.
new_entry_parent :: proc(disk: Disk, path: string) -> (parent: Directory, name: Name, message: string) {
	message = creatable_name(path)
	if message != "" {
		return 0, {}, message
	}
	names, parse_message := parse_path(disk.version, path)
	if parse_message != "" {
		return 0, {}, parse_message
	}
	parent, message = open_directory(disk, names[:len(names) - 1])
	if message != "" {
		return 0, {}, message
	}
	name = names[len(names) - 1]
	_, exists, find_message := find_entry(disk, parent, name)
	if find_message != "" {
		return 0, {}, find_message
	}
	if exists {
		return 0, {}, fmt.tprintf("%s: already exists", path)
	}
	return parent, name, ""
}

// command_ls lists a directory. With long set, the listing adds the change stamp as a third column.
command_ls :: proc(disk: Disk, path: string, long: bool, out: ^strings.Builder) -> string {
	names, message := parse_path(disk.version, path)
	if message != "" {
		return message
	}
	dir: Directory
	dir, message = open_directory(disk, names[:])
	if message != "" {
		return message
	}
	live: [dynamic]Slot
	live, message = live_entries(disk, dir)
	if message != "" {
		return message
	}
	for slot in live {
		entry := decode_entry(disk, slot)
		if is_dot_entry(entry.name) {
			continue
		}
		detail := "<DIR>" if entry.is_dir else fmt.tprintf("%d", entry.size)
		if long {
			detail = fmt.tprintf("%s\t%d", detail, entry.stamp)
		}
		fmt.sbprintf(out, "%s\t%s\n", format_name(entry), detail)
	}
	return ""
}

// create_directory allocates and fills a new subdirectory and adds its entry to parent. The dot entries
// carry no stamp: only the entry in the parent does. It returns the first cluster of the new directory.
create_directory :: proc(disk: Disk, parent: Directory, name: Name) -> (cluster: int, message: string) {
	if message = check_room(disk, parent, true, 1, "mkdir"); message != "" {
		return 0, message
	}
	chain, _ := allocate_chain(disk, 1)
	cluster = chain[0]
	write_chain(disk, chain, nil)
	encode_entry(disk, Slot(SECTOR_BYTES * cluster), Entry{name = dot_name(), is_dir = true, cluster = cluster})
	encode_entry(
		disk,
		Slot(SECTOR_BYTES * cluster + entry_bytes(disk)),
		Entry{name = dot_dot_name(), is_dir = true, cluster = int(parent)},
	)
	return cluster, add_entry(disk, parent, Entry{name = name, is_dir = true, cluster = cluster})
}

// create_file allocates a chain for the data, writes it and adds the entry to parent.
create_file :: proc(disk: Disk, parent: Directory, name: Name, data: []byte, path: string) -> string {
	if message := check_room(disk, parent, true, clusters_for(len(data)), path); message != "" {
		return message
	}
	chain, _ := allocate_chain(disk, clusters_for(len(data)))
	write_chain(disk, chain, data)
	entry := Entry{name = name, size = len(data)}
	if len(chain) > 0 {
		entry.cluster = chain[0]
	}
	return add_entry(disk, parent, entry)
}

command_mkdir :: proc(disk: Disk, path: string) -> string {
	parent, name, message := new_entry_parent(disk, path)
	if message != "" {
		return message
	}
	_, message = create_directory(disk, parent, name)
	return message
}

command_put :: proc(disk: Disk, host_path, path: string) -> string {
	data, message := read_host_file(host_path)
	if message != "" {
		return message
	}
	parent, name, parent_message := new_entry_parent(disk, path)
	if parent_message != "" {
		return parent_message
	}
	return create_file(disk, parent, name, data, path)
}

command_get :: proc(disk: Disk, path, host_path: string) -> string {
	slot, _, message := locate(disk, path)
	if message != "" {
		return message
	}
	entry := decode_entry(disk, slot)
	if entry.is_dir {
		return fmt.tprintf("%s: is a directory", path)
	}
	data: []byte
	data, message = read_chain(disk, entry.cluster, entry.size)
	if message != "" {
		return message
	}
	write_error := os.write_entire_file(host_path, data)
	if write_error != nil {
		return fmt.tprintf("host file %s: %s", host_path, os.error_string(write_error))
	}
	return ""
}

directory_is_empty :: proc(disk: Disk, dir: Directory) -> (empty: bool, message: string) {
	live, live_message := live_entries(disk, dir)
	if live_message != "" {
		return false, live_message
	}
	for slot in live {
		if !is_dot_entry(decode_entry(disk, slot).name) {
			return false, ""
		}
	}
	return true, ""
}

command_rm :: proc(disk: Disk, path: string) -> string {
	if path == "/" {
		return "cannot remove the root directory"
	}
	slot, _, message := locate(disk, path)
	if message != "" {
		return message
	}
	entry := decode_entry(disk, slot)
	if entry.is_dir {
		if entry.cluster < data_start(disk) {
			return fmt.tprintf("%s: corrupt directory entry with first cluster %d", path, entry.cluster)
		}
		empty: bool
		empty, message = directory_is_empty(disk, Directory(entry.cluster))
		if message != "" {
			return message
		}
		if !empty {
			return fmt.tprintf("%s: directory not empty", path)
		}
	}
	if entry.cluster != 0 {
		chain: [dynamic]int
		chain, message = chain_of(disk, entry.cluster)
		if message != "" {
			return message
		}
		free_chain(disk, chain)
	}
	mark_deleted(disk, slot)
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
