package disk

import "core:encoding/endian"
import "core:fmt"

// command_rename moves an entry to a new name, in the same directory or another
// (spec/disk/fat-v2.md#rename). Every check comes first. Then the new entry is added, which may
// grow its directory and takes the stamp, the old entry is marked deleted, and a moved
// directory's .. is pointed at its new parent last.
command_rename :: proc(disk: Disk, from, to: string) -> string {
	from_names, message := parse_path(disk.version, from)
	if message != "" {
		return message
	}
	if len(from_names) == 0 {
		return "cannot rename the root directory"
	}
	if message = creatable_name(to); message != "" {
		return message
	}
	to_names: [dynamic]Name
	if to_names, message = parse_path(disk.version, to); message != "" {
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
	parent, name, parent_message := new_entry_parent(disk, to)
	if parent_message != "" {
		return parent_message
	}
	if message = check_room(disk, parent, true, 0, to); message != "" {
		return message
	}
	moved := entry
	moved.name = name
	if message = add_entry(disk, parent, moved); message != "" {
		return message
	}
	mark_deleted(disk, slot)
	if entry.is_dir {
		dot_dot := SECTOR_BYTES * entry.cluster + entry_bytes(disk)
		endian.put_u32(disk.data[dot_dot + 48:][:4], .Little, u32(parent))
	}
	return ""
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
