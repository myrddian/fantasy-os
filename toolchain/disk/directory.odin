package disk

import "core:encoding/endian"
import "core:fmt"
import "core:strings"

ENTRY_BYTES :: 32
ENTRIES_PER_SECTOR :: SECTOR_BYTES / ENTRY_BYTES
ROOT_ENTRIES :: ROOT_SECTORS * ENTRIES_PER_SECTOR
DELETED :: 0xE5
ATTRIBUTE_DIRECTORY :: 0x01

NAME_PUNCTUATION :: "!#$%&'()-@^_{}~"
NAME_CHARACTERS :: "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789" + NAME_PUNCTUATION

// Name is the 8 + 3 bytes of a directory entry, uppercase and padded with spaces.
Name :: [11]byte

Entry :: struct {
	name:    Name,
	is_dir:  bool,
	cluster: int,
	size:    int,
}

// Directory 0 is the root, otherwise the first cluster of a subdirectory.
Directory :: distinct int

// Slot is the byte offset of a directory entry in the image.
Slot :: distinct int

parse_name :: proc(text: string) -> (name: Name, ok: bool) {
	for &value in name {
		value = ' '
	}
	for character in transmute([]byte)text {
		if character >= 0x80 {
			return {}, false
		}
	}
	base, dot, extension := strings.partition(text, ".")
	if len(base) < 1 || len(base) > 8 || len(extension) > 3 || (dot == "" && extension != "") {
		return {}, false
	}
	if dot != "" && len(extension) == 0 {
		return {}, false
	}
	upper := strings.to_upper(text, context.temp_allocator)
	for part, offset in ([2]string{upper[:len(base)], upper[len(base) + len(dot):]}) {
		for character, index in transmute([]byte)part {
			if strings.index_byte(NAME_CHARACTERS, character) < 0 {
				return {}, false
			}
			name[index + 8 * offset] = character
		}
	}
	return name, true
}

format_name :: proc(entry: Entry) -> string {
	name := entry.name
	base := strings.trim_right(string(name[0:8]), " ")
	extension := strings.trim_right(string(name[8:11]), " ")
	suffix := "/" if entry.is_dir else ""
	if extension == "" {
		return fmt.tprintf("%s%s", base, suffix)
	}
	return fmt.tprintf("%s.%s%s", base, extension, suffix)
}

decode_entry :: proc(disk: Disk, slot: Slot) -> Entry {
	raw := disk.data[int(slot):][:ENTRY_BYTES]
	entry := Entry{is_dir = raw[11] & ATTRIBUTE_DIRECTORY != 0}
	copy(entry.name[:], raw[0:11])
	cluster, _ := endian.get_u16(raw[26:28], .Little)
	size, _ := endian.get_u32(raw[28:32], .Little)
	entry.cluster = int(cluster)
	entry.size = int(size)
	return entry
}

encode_entry :: proc(disk: Disk, slot: Slot, entry: Entry) {
	raw := disk.data[int(slot):][:ENTRY_BYTES]
	for &value in raw {
		value = 0
	}
	name := entry.name
	copy(raw[0:11], name[:])
	raw[11] = ATTRIBUTE_DIRECTORY if entry.is_dir else 0
	endian.put_u16(raw[26:28], .Little, u16(entry.cluster))
	endian.put_u32(raw[28:32], .Little, u32(entry.size))
}

// slots_of lists every entry slot of a directory in order. The result uses the temporary allocator.
slots_of :: proc(disk: Disk, dir: Directory) -> (slots: [dynamic]Slot, message: string) {
	slots = make([dynamic]Slot, context.temp_allocator)
	if dir == 0 {
		for index in 0 ..< ROOT_ENTRIES {
			append(&slots, Slot(SECTOR_BYTES * ROOT_START + ENTRY_BYTES * index))
		}
		return slots, ""
	}
	chain, chain_message := chain_of(disk, int(dir))
	if chain_message != "" {
		return nil, chain_message
	}
	for cluster in chain {
		for index in 0 ..< ENTRIES_PER_SECTOR {
			append(&slots, Slot(SECTOR_BYTES * cluster + ENTRY_BYTES * index))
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
		if decode_entry(disk, candidate).name == name {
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
			encode_entry(disk, slot, entry)
			return ""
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
	encode_entry(disk, Slot(SECTOR_BYTES * added[0]), entry)
	return ""
}

mark_deleted :: proc(disk: Disk, slot: Slot) {
	disk.data[int(slot)] = DELETED
}
