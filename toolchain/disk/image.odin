package disk

import "core:encoding/endian"
import "core:fmt"
import "core:os"

// The layout of FAT v3 (spec/disk/fat-v3.md), the format that every command but upgrade works on.
// A cluster is one sector. FAT v1 and v2 share the 8 MiB layout of spec/disk/fat-v1.md, which
// only upgrade reads.
SECTOR_BYTES :: 512
SECTOR_COUNT :: 65536
IMAGE_BYTES :: SECTOR_BYTES * SECTOR_COUNT
TABLE_START :: 1
TABLE_SECTORS :: 256
ROOT_START :: 257
ROOT_SECTORS :: 32
DATA_START :: 289
DATA_END :: 65534 // one past the last data cluster, FFFD: FFFE and FFFF are table values
DATA_CLUSTERS :: DATA_END - DATA_START

// The 8 MiB layout of FAT v1 and v2. Its data clusters run to the last sector.
LEGACY_SECTOR_COUNT :: 16384
LEGACY_IMAGE_BYTES :: SECTOR_BYTES * LEGACY_SECTOR_COUNT
LEGACY_TABLE_SECTORS :: 64
LEGACY_ROOT_START :: 65
LEGACY_DATA_START :: 97

BOOT_MAGIC :: [4]byte{0x43, 0x33, 0x32, 0x46}
VERSION_1 :: 1
VERSION_2 :: 2
VERSION_3 :: 3

// Disk owns the image bytes, allocated by the caller: 32 MiB for v3, and at least 8 MiB for v1 and
// v2. The version is the format version of the boot block, 1, 2 or 3 for spec/disk/fat-v1.md,
// fat-v2.md and fat-v3.md.
Disk :: struct {
	data:    []byte,
	version: int,
}

// Geometry is a format's sector map. The data clusters are data_start up to, not including, data_end.
Geometry :: struct {
	sectors:       int,
	table_sectors: int,
	root_start:    int,
	data_start:    int,
	data_end:      int,
}

geometry_of :: proc(version: int) -> Geometry {
	if version == VERSION_3 {
		return {SECTOR_COUNT, TABLE_SECTORS, ROOT_START, DATA_START, DATA_END}
	}
	return {LEGACY_SECTOR_COUNT, LEGACY_TABLE_SECTORS, LEGACY_ROOT_START, LEGACY_DATA_START, LEGACY_SECTOR_COUNT}
}

data_start :: proc(disk: Disk) -> int {
	return geometry_of(disk.version).data_start
}

data_end :: proc(disk: Disk) -> int {
	return geometry_of(disk.version).data_end
}

// The boot block words after the version, at byte offsets 8, 12, 16, 20, 24 and 28.
boot_fields :: proc(version: int) -> [6]u32 {
	g := geometry_of(version)
	return {u32(g.sectors), TABLE_START, u32(g.table_sectors), u32(g.root_start), ROOT_SECTORS, u32(g.data_start)}
}

// format_image writes an empty image of the disk's version. Every table entry outside the data
// clusters is reserved.
format_image :: proc(disk: Disk) {
	for &value in disk.data {
		value = 0
	}
	magic := BOOT_MAGIC
	copy(disk.data[0:4], magic[:])
	endian.put_u32(disk.data[4:8], .Little, u32(disk.version))
	for field, index in boot_fields(disk.version) {
		endian.put_u32(disk.data[8 + 4 * index:][:4], .Little, field)
	}
	g := geometry_of(disk.version)
	for cluster in 0 ..< g.data_start {
		table_set(disk, cluster, RESERVED)
	}
	for cluster in g.data_end ..< g.sectors {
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
	if word != VERSION_1 && word != VERSION_2 && word != VERSION_3 {
		return 0, false
	}
	for field, index in boot_fields(int(word)) {
		value, _ := endian.get_u32(disk.data[8 + 4 * index:][:4], .Little)
		if value != field {
			return 0, false
		}
	}
	return int(word), true
}

// load_image reads an image file with a valid boot block: a v3 image of exactly 32 MiB, or a v1 or
// v2 image, for upgrade, of 8 MiB or of 32 MiB as a host exports one, whose bytes past 8 MiB are
// not read. The caller deletes the bytes.
load_image :: proc(path: string) -> (disk: Disk, message: string) {
	data, error := os.read_entire_file(path, context.allocator)
	if error != nil {
		return {}, fmt.tprintf("%s: %s", path, os.error_string(error))
	}
	if len(data) != IMAGE_BYTES && len(data) != LEGACY_IMAGE_BYTES {
		delete(data)
		return {}, fmt.tprintf(
			"%s: the disk image is %d bytes, but it must be %d bytes (32 MiB), or %d bytes (8 MiB) to upgrade",
			path,
			len(data),
			IMAGE_BYTES,
			LEGACY_IMAGE_BYTES,
		)
	}
	disk = Disk{data, 0}
	version, valid := boot_block_version(disk)
	if !valid {
		delete(data)
		return {}, fmt.tprintf("%s: invalid boot block", path)
	}
	if version == VERSION_3 && len(data) != IMAGE_BYTES {
		delete(data)
		return {}, fmt.tprintf(
			"%s: a FAT v3 image of %d bytes, but it must be %d bytes (32 MiB)",
			path,
			len(data),
			IMAGE_BYTES,
		)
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
