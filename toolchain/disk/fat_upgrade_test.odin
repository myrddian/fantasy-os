/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strings"
import "core:testing"

// The tool accepts v1 and v2 images only as the input of upgrade, so the tests build them in memory
// with the version-aware commands and save them as 8 MiB files. The bytes use the temporary allocator.
new_old_disk :: proc(version: int) -> Disk {
	disk := new_disk(LEGACY_IMAGE_BYTES, version, context.temp_allocator)
	format_image(disk)
	return disk
}

new_v1_disk :: proc() -> Disk {
	return new_old_disk(VERSION_1)
}

// v1_ok runs a command on an in-memory v1 or v2 disk and returns its output.
v1_ok :: proc(t: ^testing.T, disk: ^Disk, args: ..string) -> string {
	out: strings.Builder
	strings.builder_init(&out, context.temp_allocator)
	failure, message := execute(disk, args, Options{}, &out)
	testing.expectf(t, failure == .None, "v%d %v failed: %s", disk.version, args, message)
	return strings.to_string(out)
}

save_v1 :: proc(t: ^testing.T, disk: Disk, name: string) -> string {
	path := scratch_path(t, name)
	assert(os.write_entire_file(path, disk.data) == nil)
	return path
}

// build_v1_tree makes a v1 image with a deleted slot and a subdirectory that spans two clusters.
build_v1_tree :: proc(t: ^testing.T, name: string) -> string {
	disk := new_v1_disk()
	v1_ok(t, &disk, "mkdir", "/SYS")
	v1_ok(t, &disk, "put", host_file(t, "a.bin", pattern(1500)), "/ZED.TXT")
	v1_ok(t, &disk, "mkdir", "/SYS/BIN")
	v1_ok(t, &disk, "put", host_file(t, "b.bin", pattern(512)), "/SYS/BIN/TOOL.C32")
	v1_ok(t, &disk, "put", host_file(t, "c.bin", pattern(0)), "/SYS/EMPTY")
	v1_ok(t, &disk, "put", host_file(t, "d.bin", pattern(1)), "/SYS/ONE")
	v1_ok(t, &disk, "put", host_file(t, "e.bin", pattern(40)), "/GONE")
	v1_ok(t, &disk, "rm", "/GONE")
	v1_ok(t, &disk, "mkdir", "/EMPTYDIR")
	for i in 0 ..< 30 {
		v1_ok(t, &disk, "put", host_file(t, "f.bin", pattern(i * 3)), fmt.tprintf("/SYS/F%d", i))
	}
	return save_v1(t, disk, name)
}

// build_v2_tree replays the entries of build_v1_tree in the depth-first walk order of the upgrade.
build_v2_tree :: proc(t: ^testing.T, path: string) {
	expect_ok(t, path, "mkdir", "/SYS")
	expect_ok(t, path, "mkdir", "/SYS/BIN")
	expect_ok(t, path, "put", host_file(t, "b.bin", pattern(512)), "/SYS/BIN/TOOL.C32")
	expect_ok(t, path, "put", host_file(t, "c.bin", pattern(0)), "/SYS/EMPTY")
	expect_ok(t, path, "put", host_file(t, "d.bin", pattern(1)), "/SYS/ONE")
	for i in 0 ..< 30 {
		expect_ok(t, path, "put", host_file(t, "f.bin", pattern(i * 3)), fmt.tprintf("/SYS/F%d", i))
	}
	expect_ok(t, path, "put", host_file(t, "a.bin", pattern(1500)), "/ZED.TXT")
	expect_ok(t, path, "mkdir", "/EMPTYDIR")
}

@(test)
upgrade_keeps_content_and_stamps_in_walk_order :: proc(t: ^testing.T) {
	path := build_v1_tree(t, "upgrade.img")
	expect_ok(t, path, "upgrade")
	testing.expect_value(t, read_image(path)[4], 3)
	testing.expect_value(t, counter_of(path), 37)
	testing.expect_value(t, listing(t, path, "/"), "SYS/\t<DIR>\t1\nZED.TXT\t1500\t36\nEMPTYDIR/\t<DIR>\t37\n")
	sys := listing(t, path, "/SYS")
	testing.expect(t, strings.has_prefix(sys, "BIN/\t<DIR>\t2\nEMPTY\t0\t4\nONE\t1\t5\nF0\t0\t6\n"), sys)
	testing.expect(t, strings.has_suffix(sys, "F29\t87\t35\n"), sys)
	testing.expect_value(t, listing(t, path, "/SYS/BIN"), "TOOL.C32\t512\t3\n")
	testing.expect(t, slice.equal(get_file(t, path, "/zed.txt"), pattern(1500)))
	testing.expect(t, slice.equal(get_file(t, path, "/SYS/BIN/TOOL.C32"), pattern(512)))
	testing.expect(t, slice.equal(get_file(t, path, "/SYS/F29"), pattern(87)))
	testing.expect_value(t, listing(t, path, "/EMPTYDIR"), "")
}

@(test)
upgrade_equals_replaying_the_operations_on_a_v2_image :: proc(t: ^testing.T) {
	upgraded := build_v1_tree(t, "upeq1.img")
	expect_ok(t, upgraded, "upgrade")
	replayed := new_image(t, "upeq2.img")
	build_v2_tree(t, replayed)
	testing.expect(t, slice.equal(read_image(upgraded), read_image(replayed)))
}

@(test)
upgrade_failures_leave_the_v1_image_untouched :: proc(t: ^testing.T) {
	disk := new_v1_disk()
	empty := host_file(t, "empty.bin", pattern(0))
	for i in 0 ..< 300 {
		v1_ok(t, &disk, "put", empty, fmt.tprintf("/R%d", i))
	}
	path := save_v1(t, disk, "upfail.img")
	expect_rejected(t, .Error, "full", path, "upgrade")
	testing.expect_value(t, read_image(path)[4], 1)
	// A corrupt chain is reported too.
	broken := new_v1_disk()
	v1_ok(t, &broken, "put", host_file(t, "in.bin", pattern(1500)), "/F.BIN")
	broken.data[512 + 2 * 98] = 0xFF
	broken.data[512 + 2 * 98 + 1] = 0xFF
	expect_rejected(t, .Error, "corrupt", save_v1(t, broken, "upcorrupt.img"), "upgrade")
}

// build_full_v2 makes a full v2 image whose stamps are not in walk order: a rename, a rewrite and a
// deleted entry, then a file taking every cluster left.
build_full_v2 :: proc(t: ^testing.T) -> Disk {
	disk := new_old_disk(VERSION_2)
	v1_ok(t, &disk, "mkdir", "/Sys")
	v1_ok(t, &disk, "put", host_file(t, "a.bin", pattern(1500)), "/Sys/Long name with spaces.txt")
	v1_ok(t, &disk, "put", host_file(t, "b.bin", pattern(10)), "/gone")
	v1_ok(t, &disk, "put", host_file(t, "c.bin", pattern(0)), "/Empty")
	v1_ok(t, &disk, "write", host_file(t, "d.bin", pattern(700)), "/Sys/Long name with spaces.txt")
	v1_ok(t, &disk, "rm", "/gone")
	v1_ok(t, &disk, "mkdir", "/Sys/Inner")
	v1_ok(t, &disk, "rename", "/Empty", "/Sys/Inner/Moved")
	free := free_cluster_count(disk)
	v1_ok(t, &disk, "put", host_file(t, "fill.bin", pattern(free * SECTOR_BYTES)), "/FILL")
	testing.expect_value(t, free_cluster_count(disk), 0)
	return disk
}

// old_listing is ls -l of a directory of an in-memory v2 disk.
old_listing :: proc(t: ^testing.T, disk: Disk, dir: string) -> string {
	out: strings.Builder
	strings.builder_init(&out, context.temp_allocator)
	message := command_ls(disk, dir, true, &out)
	testing.expectf(t, message == "", "ls -l %s failed: %s", dir, message)
	return strings.to_string(out)
}

@(test)
upgrade_of_a_full_v2_image_keeps_files_and_stamps :: proc(t: ^testing.T) {
	old := build_full_v2(t)
	path := save_v1(t, old, "upfull2.img")
	expect_ok(t, path, "upgrade")
	image := read_image(path)
	testing.expect_value(t, len(image), IMAGE_BYTES)
	testing.expect_value(t, image[4], 3)
	testing.expect_value(t, counter_of(path), int(change_counter(old)))
	for dir in ([]string{"/", "/Sys", "/Sys/Inner"}) {
		testing.expect_value(t, listing(t, path, dir), old_listing(t, old, dir))
	}
	for file in ([]string{"/FILL", "/Sys/Long name with spaces.txt", "/Sys/Inner/Moved"}) {
		target := scratch_path(t, "old.bin")
		v1_ok(t, &old, "get", file, target)
		testing.expect(t, slice.equal(get_file(t, path, file), read_image(target)), file)
	}
	// The v3 disk has room for the rest of its clusters.
	free := data_clusters() - legacy_data_clusters()
	expect_ok(t, path, "put", host_file(t, "more.bin", pattern(free * SECTOR_BYTES)), "/MORE")
}

// A host exports a v2 disk as 32 MiB, its 8 MiB followed by zeros, and upgrade takes that too.
@(test)
upgrade_takes_a_v2_image_exported_at_32_mib :: proc(t: ^testing.T) {
	old := new_old_disk(VERSION_2)
	v1_ok(t, &old, "put", host_file(t, "a.bin", pattern(900)), "/A")
	padded := make([]byte, IMAGE_BYTES, context.temp_allocator)
	copy(padded, old.data)
	path := host_file(t, "uppad.img", padded)
	expect_ok(t, path, "upgrade")
	testing.expect_value(t, listing(t, path, "/"), "A\t900\t1\n")
	testing.expect(t, slice.equal(get_file(t, path, "/A"), pattern(900)))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
