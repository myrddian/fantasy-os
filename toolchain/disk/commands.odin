package disk

import "core:fmt"
import "core:os"
import "core:strings"

DOT_NAME :: Name{'.', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '}
DOT_DOT_NAME :: Name{'.', '.', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '}

// The commands change the disk in memory. run replaces the image file only when one succeeds.

// locate finds the entry that a path names, with the directory that holds it.
locate :: proc(disk: Disk, path: string) -> (slot: Slot, parent: Directory, message: string) {
	names, parse_message := parse_path(path)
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
	names, parse_message := parse_path(path)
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

command_ls :: proc(disk: Disk, path: string, out: ^strings.Builder) -> string {
	names, message := parse_path(path)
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
		if entry.name == DOT_NAME || entry.name == DOT_DOT_NAME {
			continue
		}
		detail := "<DIR>" if entry.is_dir else fmt.tprintf("%d", entry.size)
		fmt.sbprintf(out, "%s\t%s\n", format_name(entry), detail)
	}
	return ""
}

command_mkdir :: proc(disk: Disk, path: string) -> string {
	parent, name, message := new_entry_parent(disk, path)
	if message != "" {
		return message
	}
	chain, ok := allocate_chain(disk, 1)
	if !ok {
		return "not enough space on the disk"
	}
	cluster := chain[0]
	write_chain(disk, chain, nil)
	encode_entry(disk, Slot(SECTOR_BYTES * cluster), Entry{name = DOT_NAME, is_dir = true, cluster = cluster})
	encode_entry(
		disk,
		Slot(SECTOR_BYTES * cluster + ENTRY_BYTES),
		Entry{name = DOT_DOT_NAME, is_dir = true, cluster = int(parent)},
	)
	return add_entry(disk, parent, Entry{name = name, is_dir = true, cluster = cluster})
}

command_put :: proc(disk: Disk, host_path, path: string) -> string {
	data, read_error := os.read_entire_file(host_path, context.temp_allocator)
	if read_error != nil {
		return fmt.tprintf("host file %s: %s", host_path, os.error_string(read_error))
	}
	parent, name, message := new_entry_parent(disk, path)
	if message != "" {
		return message
	}
	chain, ok := allocate_chain(disk, (len(data) + SECTOR_BYTES - 1) / SECTOR_BYTES)
	if !ok {
		return fmt.tprintf("%s: not enough space on the disk", path)
	}
	write_chain(disk, chain, data)
	entry := Entry{name = name, size = len(data)}
	if len(chain) > 0 {
		entry.cluster = chain[0]
	}
	return add_entry(disk, parent, entry)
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
		name := decode_entry(disk, slot).name
		if name != DOT_NAME && name != DOT_DOT_NAME {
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
		if entry.cluster < DATA_START {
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
