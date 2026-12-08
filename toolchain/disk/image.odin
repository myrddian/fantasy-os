/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"
import "core:fmt"
import "core:os"

// The sizes that format and upgrade choose. Every other command takes its geometry from the boot
// block (geometry.odin). FAT v1 and v2 media are 8 MiB, which only upgrade reads.
SECTOR_BYTES :: 512
FORMAT_SECTORS :: 65536
IMAGE_BYTES :: SECTOR_BYTES * FORMAT_SECTORS
LEGACY_IMAGE_BYTES :: 8 * 1024 * 1024

BOOT_MAGIC :: [4]byte{0x43, 0x33, 0x32, 0x46}
VERSION_1 :: 1
VERSION_2 :: 2
VERSION_3 :: 3

// Disk owns the image bytes, allocated by the caller: 32 MiB for v3, and at least 8 MiB for v1 and
// v2. The version is the format version of the boot block, 1, 2 or 3 for spec/disk/fat-v1.md,
// fat-v2.md and fat-v3.md, and the geometry is the boot block's.
Disk :: struct {
	data:     []byte,
	version:  int,
	geometry: Geometry,
}

// new_disk allocates an empty disk of the given size, with the geometry that format gives it.
new_disk :: proc(bytes, version: int, allocator := context.allocator) -> Disk {
	return Disk{make([]byte, bytes, allocator), version, geometry_for(bytes / SECTOR_BYTES)}
}

data_start :: proc(disk: Disk) -> int {
	return disk.geometry.data_start
}

data_end :: proc(disk: Disk) -> int {
	return disk.geometry.data_end
}

// format_image writes an empty image of the disk's version and geometry. Every table entry outside
// the data clusters is reserved.
format_image :: proc(disk: Disk) {
	for &value in disk.data {
		value = 0
	}
	magic := BOOT_MAGIC
	copy(disk.data[0:4], magic[:])
	endian.put_u32(disk.data[4:8], .Little, u32(disk.version))
	g := disk.geometry
	write_geometry(disk.data, g)
	for cluster in 0 ..< g.data_start {
		table_set(disk, cluster, RESERVED)
	}
	for cluster in g.data_end ..< g.sectors {
		table_set(disk, cluster, RESERVED)
	}
}

// boot_block_version returns the format version of an image whose magic and version are valid.
boot_block_version :: proc(data: []byte) -> (version: int, ok: bool) {
	magic := BOOT_MAGIC
	for value, index in magic {
		if data[index] != value {
			return 0, false
		}
	}
	word, _ := endian.get_u32(data[4:8], .Little)
	if word != VERSION_1 && word != VERSION_2 && word != VERSION_3 {
		return 0, false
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
	version, valid := boot_block_version(data)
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
	medium := (len(data) if version == VERSION_3 else LEGACY_IMAGE_BYTES) / SECTOR_BYTES
	geometry, geometry_message := read_geometry(data, medium)
	if geometry_message != "" {
		delete(data)
		return {}, fmt.tprintf("%s: invalid boot block: %s", path, geometry_message)
	}
	return Disk{data, version, geometry}, ""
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
