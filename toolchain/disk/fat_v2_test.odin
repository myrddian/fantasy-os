/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"
import "core:fmt"
import "core:slice"
import "core:strings"
import "core:testing"

NAME_40 :: "abcdefghij0123456789ABCDEFGHIJ.txt.longx"

counter_of :: proc(path: string) -> int {
	value, _ := endian.get_u32(read_image(path)[32:36], .Little)
	return int(value)
}

// stamps lists "NAME stamp" for each entry of a directory, from ls -l.
listing :: proc(t: ^testing.T, path, dir: string) -> string {
	return expect_ok(t, path, "ls", "-l", dir)
}

u32_at :: proc(image: []byte, offset: int) -> int {
	value, _ := endian.get_u32(image[offset:][:4], .Little)
	return int(value)
}

@(test)
format_writes_version_3_and_a_zero_counter :: proc(t: ^testing.T) {
	path := new_image(t, "v2fmt.img")
	image := read_image(path)
	testing.expect_value(t, len(image), IMAGE_BYTES)
	testing.expect(t, slice.equal(image[0:8], []byte{0x43, 0x33, 0x32, 0x46, 3, 0, 0, 0}))
	testing.expect_value(t, u32_at(image, 28), first_data())
	testing.expect_value(t, counter_of(path), 0)
	testing.expect(t, slice.equal(image[36:512], make([]byte, 476, context.temp_allocator)))
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "")
}

@(test)
entries_use_the_64_byte_layout :: proc(t: ^testing.T) {
	path := new_image(t, "v2raw.img")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(700)), "/Mixed.Case_name")
	image := read_image(path)
	entry := image[root_byte():][:64]
	testing.expect(t, strings.has_prefix(string(entry[:40]), "Mixed.Case_name"))
	testing.expect(t, slice.equal(entry[15:40], make([]byte, 25, context.temp_allocator)))
	testing.expect_value(t, entry[40], 0)
	testing.expect(t, slice.equal(entry[41:44], []byte{0, 0, 0}))
	testing.expect_value(t, u32_at(image, root_byte() + 44), 1)
	testing.expect_value(t, u32_at(image, root_byte() + 48), v3().data_start)
	testing.expect_value(t, u32_at(image, root_byte() + 52), 700)
	testing.expect(t, slice.equal(entry[56:64], make([]byte, 8, context.temp_allocator)))
	expect_ok(t, path, "mkdir", "/Dir")
	image = read_image(path)
	testing.expect_value(t, image[root_byte() + 64 + 40], ATTRIBUTE_DIRECTORY)
	// The dot entries sit in the new directory's cluster and carry no stamp.
	dir := SECTOR_BYTES * u32_at(image, root_byte() + 64 + 48)
	testing.expect_value(t, string(image[dir:][:2]), ".\x00")
	testing.expect_value(t, string(image[dir + 64:][:3]), "..\x00")
	testing.expect_value(t, u32_at(image, dir + 44), 0)
	testing.expect_value(t, u32_at(image, dir + 64 + 44), 0)
	testing.expect_value(t, u32_at(image, dir + 64 + 48), 0)
}

@(test)
every_change_takes_the_next_stamp_in_order :: proc(t: ^testing.T) {
	path := new_image(t, "v2stamp.img")
	expect_ok(t, path, "mkdir", "/D")
	testing.expect_value(t, counter_of(path), 1)
	expect_ok(t, path, "put", host_file(t, "a.bin", pattern(10)), "/D/A.TXT")
	testing.expect_value(t, counter_of(path), 2)
	expect_ok(t, path, "write", host_file(t, "b.bin", pattern(600)), "/new.txt")
	testing.expect_value(t, counter_of(path), 3)
	expect_ok(t, path, "append", host_file(t, "c.bin", pattern(30)), "/D/a.txt")
	testing.expect_value(t, counter_of(path), 4)
	expect_ok(t, path, "write", host_file(t, "d.bin", pattern(5)), "/D/A.TXT")
	testing.expect_value(t, counter_of(path), 5)
	testing.expect_value(t, listing(t, path, "/"), "D/\t<DIR>\t1\nnew.txt\t600\t3\n")
	testing.expect_value(t, listing(t, path, "/D"), "A.TXT\t5\t5\n")
	// Appending to a missing name is a write, and it stamps once.
	expect_ok(t, path, "append", host_file(t, "e.bin", pattern(5)), "/Fresh")
	testing.expect_value(t, counter_of(path), 6)
	testing.expect_value(t, listing(t, path, "/"), "D/\t<DIR>\t1\nnew.txt\t600\t3\nFresh\t5\t6\n")
}

@(test)
rm_and_appending_nothing_write_no_stamp :: proc(t: ^testing.T) {
	path := new_image(t, "v2nostamp.img")
	expect_ok(t, path, "put", host_file(t, "a.bin", pattern(10)), "/A")
	expect_ok(t, path, "put", host_file(t, "b.bin", pattern(10)), "/B")
	expect_ok(t, path, "append", host_file(t, "empty.bin", pattern(0)), "/A")
	testing.expect_value(t, counter_of(path), 2)
	expect_ok(t, path, "rm", "/A")
	testing.expect_value(t, counter_of(path), 2)
	testing.expect_value(t, listing(t, path, "/"), "B\t10\t2\n")
}

@(test)
a_write_keeps_the_stored_name :: proc(t: ^testing.T) {
	path := new_image(t, "v2keep.img")
	expect_ok(t, path, "put", host_file(t, "a.bin", pattern(10)), "/ReadMe.Txt")
	expect_ok(t, path, "write", host_file(t, "b.bin", pattern(20)), "/README.TXT")
	expect_ok(t, path, "append", host_file(t, "c.bin", pattern(20)), "/readme.txt")
	testing.expect_value(t, listing(t, path, "/"), "ReadMe.Txt\t40\t3\n")
}

@(test)
names_of_40_bytes_are_accepted_and_41_rejected :: proc(t: ^testing.T) {
	path := new_image(t, "v2len.img")
	testing.expect_value(t, len(NAME_40), 40)
	source := host_file(t, "in.bin", pattern(10))
	expect_ok(t, path, "put", source, fmt.tprintf("/%s", NAME_40))
	expect_ok(t, path, "mkdir", fmt.tprintf("/%s2", NAME_40[1:]))
	testing.expect_value(t, listing(t, path, "/"), fmt.tprintf("%s\t10\t1\n%s2/\t<DIR>\t2\n", NAME_40, NAME_40[1:]))
	testing.expect(t, slice.equal(read_image(path)[root_byte():][:40], transmute([]byte)string(NAME_40)))
	too_long := fmt.tprintf("/%sx", NAME_40)
	expect_rejected(t, .Error, "name", path, "put", source, too_long)
	expect_rejected(t, .Error, "name", path, "mkdir", too_long)
	expect_rejected(t, .Error, "name", path, "write", source, too_long)
	expect_rejected(t, .Error, "name", path, "append", source, too_long)
}

@(test)
v2_names_reject_slash_nul_and_non_ascii :: proc(t: ^testing.T) {
	path := new_image(t, "v2chars.img")
	source := host_file(t, "in.bin", pattern(1))
	expect_rejected(t, .Error, "name", path, "put", source, "/café")
	expect_rejected(t, .Error, "name", path, "put", source, "/a\x7Fb")
	expect_rejected(t, .Error, "name", path, "put", source, "/a\x00b")
	expect_rejected(t, .Error, "name", path, "put", source, "/a\tb")
	expect_rejected(t, .Error, "name", path, "put", source, "/a\x01b")
	expect_rejected(t, .Error, "name", path, "mkdir", "/a\nb")
	expect_ok(t, path, "put", source, "/a b~.c")
	testing.expect_value(t, listing(t, path, "/"), "a b~.c\t1\t1\n")
}

@(test)
lookup_ignores_case_and_a_duplicate_is_refused :: proc(t: ^testing.T) {
	path := new_image(t, "v2case.img")
	data := pattern(900)
	expect_ok(t, path, "mkdir", "/Include")
	expect_ok(t, path, "put", host_file(t, "in.bin", data), "/Include/Codegen_Context.h")
	testing.expect(t, slice.equal(get_file(t, path, "/INCLUDE/codegen_context.H"), data))
	testing.expect_value(t, listing(t, path, "/inClude"), "Codegen_Context.h\t900\t2\n")
	source := host_file(t, "one.bin", pattern(1))
	expect_rejected(t, .Error, "exists", path, "put", source, "/include/CODEGEN_CONTEXT.h")
	expect_rejected(t, .Error, "exists", path, "mkdir", "/INCLUDE")
	expect_rejected(t, .Error, "is a directory", path, "write", source, "/INCLUDE")
	expect_ok(t, path, "rm", "/INCLUDE/CODEGEN_context.h")
	expect_ok(t, path, "rm", "/include")
}

@(test)
failed_commands_leave_the_image_and_counter_untouched :: proc(t: ^testing.T) {
	path := new_image(t, "v2fail.img")
	source := host_file(t, "in.bin", pattern(2000))
	expect_ok(t, path, "mkdir", "/DIR")
	expect_ok(t, path, "put", source, "/ONE")
	expect_rejected(t, .Error, "name", path, "put", source, fmt.tprintf("/%sx", NAME_40))
	expect_rejected(t, .Error, "name", path, "mkdir", "/bad/../x\x01\x00")
	expect_rejected(t, .Error, "not found", path, "put", source, "/NOPE/X")
	expect_rejected(t, .Error, "not found", path, "mkdir", "/NOPE/X")
	expect_rejected(t, .Error, "not found", path, "write", source, "/NOPE/X")
	expect_rejected(t, .Error, "not found", path, "append", source, "/NOPE/X")
	expect_rejected(t, .Error, "exists", path, "put", source, "/one")
	expect_rejected(t, .Error, "is a directory", path, "append", source, "/dir")
	testing.expect_value(t, counter_of(path), 2)
	// A full disk refuses every command that allocates.
	free_bytes := (data_clusters() - 5) * SECTOR_BYTES
	expect_ok(t, path, "put", host_file(t, "fill.bin", pattern(free_bytes)), "/FILL")
	filled := counter_of(path)
	one := host_file(t, "one.bin", pattern(1))
	expect_rejected(t, .Error, "space", path, "put", one, "/Z")
	expect_rejected(t, .Error, "space", path, "write", host_file(t, "huge.bin", pattern(4000)), "/ONE")
	expect_rejected(t, .Error, "space", path, "write", host_file(t, "huge2.bin", pattern(4000)), "/NEWER")
	expect_rejected(t, .Error, "space", path, "append", host_file(t, "huge3.bin", pattern(4000)), "/ONE")
	expect_rejected(t, .Error, "space", path, "mkdir", "/D2")
	testing.expect_value(t, counter_of(path), filled)
	expect_ok(t, path, "rm", "/ONE")
	expect_ok(t, path, "put", host_file(t, "four.bin", pattern(2048)), "/FOUR")
	expect_rejected(t, .Error, "space", path, "mkdir", "/D2")
	testing.expect_value(t, counter_of(path), filled + 1)
}

@(test)
a_full_v2_root_holds_256_entries :: proc(t: ^testing.T) {
	path := new_image(t, "v2root.img")
	empty := host_file(t, "empty.bin", pattern(0))
	for i in 0 ..< 256 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/R%d", i))
	}
	testing.expect_value(t, counter_of(path), 256)
	expect_rejected(t, .Error, "full", path, "put", empty, "/OVER")
	expect_rejected(t, .Error, "full", path, "mkdir", "/OVER")
	testing.expect_value(t, counter_of(path), 256)
}

@(test)
a_v2_subdirectory_grows_after_eight_entries_per_cluster :: proc(t: ^testing.T) {
	path := new_image(t, "v2grow.img")
	empty := host_file(t, "empty.bin", pattern(0))
	expect_ok(t, path, "mkdir", "/D")
	for i in 0 ..< 14 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/D/file-%d", i))
	}
	image := read_image(path)
	first := u32_at(image, root_byte() + 48)
	testing.expect_value(t, table_entry(image, first), first + 1)
	testing.expect_value(t, table_entry(image, first + 1), CHAIN_END)
	expect_ok(t, path, "put", empty, "/D/file-14")
	testing.expect_value(t, table_entry(read_image(path), first + 1), first + 2)
	testing.expect_value(t, strings.count(expect_ok(t, path, "ls", "/D"), "\n"), 15)
}

// expect_v1_refused runs a command on a v1 or v2 image and wants the upgrade hint with the image unchanged.
expect_v1_refused :: proc(t: ^testing.T, path: string, command: ..string) {
	before := slice.clone(read_image(path), context.temp_allocator)
	args := slice.concatenate([][]string{{path}, command}, context.temp_allocator)
	failure, message, _ := cli(..args)
	testing.expectf(t, failure == .Error && strings.contains(message, "upgrade"), "%v: %v %q", command, failure, message)
	testing.expect(t, slice.equal(read_image(path), before))
}

@(test)
v1_and_v2_images_are_refused_by_every_command_but_upgrade :: proc(t: ^testing.T) {
	for version in ([]int{VERSION_1, VERSION_2}) {
		disk := new_old_disk(version)
		v1_ok(t, &disk, "put", host_file(t, "in.bin", pattern(10)), "/A.TXT")
		path := save_v1(t, disk, "v1refused.img")
		expect_v1_refused(t, path, "ls", "/")
		expect_v1_refused(t, path, "ls", "-l", "/")
		expect_v1_refused(t, path, "mkdir", "/D")
		expect_v1_refused(t, path, "put", host_file(t, "in.bin", pattern(10)), "/B.TXT")
		expect_v1_refused(t, path, "get", "/A.TXT", scratch_path(t, "x.bin"))
		expect_v1_refused(t, path, "rm", "/A.TXT")
		expect_v1_refused(t, path, "rename", "/A.TXT", "/B.TXT")
		expect_ok(t, path, "upgrade")
		testing.expect_value(t, listing(t, path, "/"), "A.TXT\t10\t1\n")
	}
}

@(test)
upgrade_is_refused_on_a_v3_image :: proc(t: ^testing.T) {
	path := new_image(t, "v2up.img")
	expect_rejected(t, .Error, "already", path, "upgrade")
}

@(test)
v2_chain_corruption_is_reported :: proc(t: ^testing.T) {
	path := new_image(t, "v2corrupt.img")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(1500)), "/F")
	image := slice.clone(read_image(path), context.temp_allocator)
	set_table(image, v3().data_start + 1, u16(v3().data_start))
	loop := host_file(t, "v2loop.img", image)
	expect_rejected(t, .Error, "corrupt", loop, "get", "/F", scratch_path(t, "x.bin"))
	expect_rejected(t, .Error, "corrupt", loop, "append", host_file(t, "one.bin", pattern(1)), "/F")
}

@(test)
unknown_boot_blocks_and_bad_option_use_are_refused :: proc(t: ^testing.T) {
	path := new_image(t, "v3.img")
	image := slice.clone(read_image(path), context.temp_allocator)
	image[4] = 4
	expect_rejected(t, .Error, "boot block", host_file(t, "v4bad.img", image), "ls", "/")
	// Every geometry word is checked against the medium, the failure naming the field, and a v3 boot
	// block needs a 32 MiB image.
	fields := []string{"total sectors", "table start", "root start", "root start", "root sectors", "data start"}
	for field, index in fields {
		image = slice.clone(read_image(path), context.temp_allocator)
		image[8 + 4 * index] -= 1
		expect_rejected(t, .Error, field, host_file(t, "geometry.img", image), "ls", "/")
	}
	short := host_file(t, "v3short.img", read_image(path)[:LEGACY_IMAGE_BYTES])
	expect_rejected(t, .Error, fmt.tprintf("must be %d bytes", IMAGE_BYTES), short, "ls", "/")
	// The transitional --v2 option is gone: it now reads as an image name.
	failure, _, _ := cli("--v2", path, "format")
	testing.expect_value(t, failure, Failure.Usage)
	failure, _, _ = cli(path, "ls", "-l")
	testing.expect_value(t, failure, Failure.Usage)
	failure, _, _ = cli(path, "upgrade", "extra")
	testing.expect_value(t, failure, Failure.Usage)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
