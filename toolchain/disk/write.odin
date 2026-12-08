/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"
import "core:os"

// write and append follow the order of effects in spec/disk/fat-v1.md and fat-v2.md, so the kernel
// produces the same image.

// file_target resolves a path that names a file or can name a new one. When the file exists, slot and
// entry describe it. A directory is refused.
file_target :: proc(
	disk: Disk,
	path: string,
) -> (
	parent: Directory,
	name: Name,
	slot: Slot,
	entry: Entry,
	exists: bool,
	message: string,
) {
	message = creatable_name(path)
	if message != "" {
		return
	}
	names, parse_message := parse_path(disk.version, path)
	if parse_message != "" {
		message = parse_message
		return
	}
	parent, message = open_directory(disk, names[:len(names) - 1])
	if message != "" {
		return
	}
	name = names[len(names) - 1]
	slot, exists, message = find_entry(disk, parent, name)
	if message != "" || !exists {
		return
	}
	entry = decode_entry(disk, slot)
	if entry.is_dir {
		message = fmt.tprintf("%s: is a directory", path)
	}
	return
}

read_host_file :: proc(host_path: string) -> (data: []byte, message: string) {
	error: os.Error
	data, error = os.read_entire_file(host_path, context.temp_allocator)
	if error != nil {
		return nil, fmt.tprintf("host file %s: %s", host_path, os.error_string(error))
	}
	return data, ""
}

clusters_for :: proc(bytes: int) -> int {
	return (bytes + SECTOR_BYTES - 1) / SECTOR_BYTES
}

// file_chain lists the clusters of a file entry and checks that the chain length matches its size.
file_chain :: proc(disk: Disk, entry: Entry) -> (chain: [dynamic]int, message: string) {
	if entry.size == 0 && entry.cluster == 0 {
		return make([dynamic]int, context.temp_allocator), ""
	}
	if entry.size == 0 || entry.cluster == 0 {
		return nil, "corrupt file: its size and first cluster disagree"
	}
	chain, message = chain_of(disk, entry.cluster)
	if message == "" && len(chain) != clusters_for(entry.size) {
		return nil, "corrupt cluster chain: its length does not match the file size"
	}
	return chain, message
}

// command_write creates a file or replaces it. A replacement takes its new chain while the old one is
// still allocated, rewrites the entry in its slot and frees the old chain last.
command_write :: proc(disk: Disk, host_path, path: string) -> string {
	data, message := read_host_file(host_path)
	if message != "" {
		return message
	}
	parent, name, slot, old_entry, exists, target_message := file_target(disk, path)
	if target_message != "" {
		return target_message
	}
	old_chain: [dynamic]int
	if exists {
		old_chain, message = file_chain(disk, old_entry)
		if message != "" {
			return message
		}
	}
	// The old chain stays allocated, so the whole new chain must fit beside it.
	if message = check_room(disk, parent, !exists, clusters_for(len(data)), path); message != "" {
		return message
	}
	chain, _ := allocate_chain(disk, clusters_for(len(data)))
	write_chain(disk, chain, data)
	entry := Entry{name = name, size = len(data)}
	if len(chain) > 0 {
		entry.cluster = chain[0]
	}
	if !exists {
		return add_entry(disk, parent, entry)
	}
	// The slot keeps its stored name and attribute: only the stamp, cluster and size change.
	old_entry.cluster, old_entry.size = entry.cluster, entry.size
	if message = store_entry(disk, slot, old_entry); message != "" {
		return message
	}
	free_chain(disk, old_chain)
	return ""
}

// command_append extends a file. New clusters are linked after the old end, the data is written with the
// last partial cluster first, and the size is updated last. A missing file is created as by write.
command_append :: proc(disk: Disk, host_path, path: string) -> string {
	data, message := read_host_file(host_path)
	if message != "" {
		return message
	}
	_, _, slot, entry, exists, target_message := file_target(disk, path)
	if target_message != "" {
		return target_message
	}
	if !exists {
		return command_write(disk, host_path, path)
	}
	chain: [dynamic]int
	chain, message = file_chain(disk, entry)
	if message != "" {
		return message
	}
	if len(data) == 0 {
		return ""
	}
	grown := clusters_for(entry.size + len(data)) - len(chain)
	if message = check_room(disk, 0, false, grown, path); message != "" {
		return message
	}
	added, _ := allocate_chain(disk, grown)
	if len(chain) > 0 && len(added) > 0 {
		table_set(disk, chain[len(chain) - 1], u16(added[0]))
	}
	store_appended(disk, chain, added, entry.size, data)
	if len(chain) == 0 {
		entry.cluster = added[0]
	}
	entry.size += len(data)
	return store_entry(disk, slot, entry)
}

// store_appended writes data after the first size bytes of old followed by added. The last partial
// cluster of the old chain is filled first, and the added clusters are zeroed beforehand.
store_appended :: proc(disk: Disk, old, added: [dynamic]int, size: int, data: []byte) {
	for cluster in added {
		for &value in sector(disk, cluster) {
			value = 0
		}
	}
	for done := 0; done < len(data); {
		position := size + done
		index := position / SECTOR_BYTES
		cluster := old[index] if index < len(old) else added[index - len(old)]
		offset := position % SECTOR_BYTES
		count := min(SECTOR_BYTES - offset, len(data) - done)
		copy(sector(disk, cluster)[offset:], data[done:][:count])
		done += count
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
