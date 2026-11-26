package disk

import "core:encoding/endian"
import "core:fmt"
import "core:os"

// The layout is pinned in spec/disk/fat-v1.md and fat-v2.md, which share it. A cluster is one sector.
SECTOR_BYTES :: 512
SECTOR_COUNT :: 16384
IMAGE_BYTES :: SECTOR_BYTES * SECTOR_COUNT
TABLE_START :: 1
TABLE_SECTORS :: 64
ROOT_START :: 65
ROOT_SECTORS :: 32
DATA_START :: 97
DATA_CLUSTERS :: SECTOR_COUNT - DATA_START

BOOT_MAGIC :: [4]byte{0x43, 0x33, 0x32, 0x46}
VERSION_1 :: 1
VERSION_2 :: 2

// Disk owns the 8 MiB image bytes, allocated by the caller. The version is the format version
// of the boot block: 1 for spec/disk/fat-v1.md, 2 for spec/disk/fat-v2.md.
Disk :: struct {
	data:    []byte,
	version: int,
}

// The boot block words after the version, at byte offsets 8, 12, 16, 20, 24 and 28.
BOOT_FIELDS :: [6]u32{SECTOR_COUNT, TABLE_START, TABLE_SECTORS, ROOT_START, ROOT_SECTORS, DATA_START}

format_image :: proc(disk: Disk) {
	for &value in disk.data {
		value = 0
	}
	magic := BOOT_MAGIC
	copy(disk.data[0:4], magic[:])
	endian.put_u32(disk.data[4:8], .Little, u32(disk.version))
	for field, index in BOOT_FIELDS {
		endian.put_u32(disk.data[8 + 4 * index:][:4], .Little, field)
	}
	for cluster in 0 ..< DATA_START {
		table_set(disk, cluster, RESERVED)
	}
}

// boot_block_version returns the format version of an image whose magic and fields are valid.
boot_block_version :: proc(disk: Disk) -> (version: int, ok: bool) {
	magic := BOOT_MAGIC
	for value, index in magic {
		if disk.data[index] != value {
			return 0, false
		}
	}
	word, _ := endian.get_u32(disk.data[4:8], .Little)
	if word != VERSION_1 && word != VERSION_2 {
		return 0, false
	}
	for field, index in BOOT_FIELDS {
		value, _ := endian.get_u32(disk.data[8 + 4 * index:][:4], .Little)
		if value != field {
			return 0, false
		}
	}
	return int(word), true
}

// load_image reads an image file of exactly 8 MiB with a valid v1 or v2 boot block. The caller deletes the bytes.
load_image :: proc(path: string) -> (disk: Disk, message: string) {
	data, error := os.read_entire_file(path, context.allocator)
	if error != nil {
		return {}, fmt.tprintf("%s: %s", path, os.error_string(error))
	}
	if len(data) != IMAGE_BYTES {
		delete(data)
		return {}, fmt.tprintf("%s: not a disk image of exactly 8 MiB", path)
	}
	disk = Disk{data, 0}
	version, valid := boot_block_version(disk)
	if !valid {
		delete(data)
		return {}, fmt.tprintf("%s: invalid boot block", path)
	}
	disk.version = version
	return disk, ""
}

// save_image writes a complete copy beside the image and renames it over the image, so a
// failure leaves the original untouched.
save_image :: proc(path: string, disk: Disk) -> string {
	temp := fmt.tprintf("%s.tmp", path)
	write_error := os.write_entire_file(temp, disk.data)
	if write_error != nil {
		os.remove(temp)
		return fmt.tprintf("%s: %s", temp, os.error_string(write_error))
	}
	rename_error := os.rename(temp, path)
	if rename_error != nil {
		os.remove(temp)
		return fmt.tprintf("%s: %s", path, os.error_string(rename_error))
	}
	return ""
}
