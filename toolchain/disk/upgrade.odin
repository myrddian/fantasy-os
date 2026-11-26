package disk

import "core:fmt"

MAX_NESTING :: 64

// upgrade_image rebuilds a v1 image as a v2 image in a new disk. The result equals a freshly formatted
// v2 image into which every file and directory is created in depth-first walk order, each directory
// entry before its contents and the entries of a directory in slot order. The counter therefore
// ends at the number of entries. Deleted slots are dropped, and clusters are allocated afresh.
upgrade_image :: proc(old: Disk) -> (upgraded: Disk, message: string) {
	upgraded = Disk{make([]byte, IMAGE_BYTES), VERSION_2}
	format_image(upgraded)
	message = copy_directory(old, 0, upgraded, 0, 0)
	if message != "" {
		delete(upgraded.data)
		return {}, message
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
	for slot in live {
		entry := decode_entry(old, slot)
		if is_dot_entry(entry.name) {
			continue
		}
		if _, valid := parse_name(VERSION_2, name_string(entry.name)); !valid {
			return fmt.tprintf("%s: name is not valid in FAT v2", name_string(entry.name))
		}
		if entry.is_dir {
			message = copy_subdirectory(old, entry, upgraded, into, depth)
		} else {
			message = copy_file(old, entry, upgraded, into)
		}
		if message != "" {
			return message
		}
	}
	return ""
}

copy_subdirectory :: proc(old: Disk, entry: Entry, upgraded: Disk, into: Directory, depth: int) -> string {
	if entry.cluster < DATA_START {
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
