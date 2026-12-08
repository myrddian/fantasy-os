/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"
import "core:slice"
import "core:strings"
import "core:testing"

@(test)
rename_moves_a_file_across_directories_with_a_fresh_stamp :: proc(t: ^testing.T) {
	path := new_image(t, "rnfile.img")
	data := pattern(700)
	expect_ok(t, path, "put", host_file(t, "in.bin", data), "/Old.txt")
	expect_ok(t, path, "mkdir", "/D")
	expect_ok(t, path, "rename", "/old.TXT", "/d/Moved.Txt")
	testing.expect_value(t, counter_of(path), 3)
	testing.expect_value(t, listing(t, path, "/"), "D/\t<DIR>\t2\n")
	testing.expect_value(t, listing(t, path, "/D"), "Moved.Txt\t700\t3\n")
	testing.expect(t, slice.equal(get_file(t, path, "/D/MOVED.TXT"), data))
	// The old slot is marked deleted and keeps its other bytes, stamp included.
	image := read_image(path)
	testing.expect_value(t, image[root_byte()], DELETED)
	testing.expect_value(t, string(image[root_byte() + 1:][:6]), "ld.txt")
	testing.expect_value(t, u32_at(image, root_byte() + 44), 1)
	testing.expect_value(t, u32_at(image, root_byte() + 48), v3().data_start)
}

@(test)
rename_within_a_directory_adds_the_new_entry_before_deleting_the_old :: proc(t: ^testing.T) {
	path := new_image(t, "rnsame.img")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(10)), "/A")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(10)), "/B")
	expect_ok(t, path, "rename", "/A", "/C")
	testing.expect_value(t, listing(t, path, "/"), "B\t10\t2\nC\t10\t3\n")
	image := read_image(path)
	testing.expect_value(t, image[root_byte()], DELETED)
	testing.expect_value(t, string(image[root_byte() + 128:][:2]), "C\x00")
}

@(test)
renaming_a_directory_repoints_its_dot_dot :: proc(t: ^testing.T) {
	path := new_image(t, "rndir.img")
	expect_ok(t, path, "mkdir", "/P")
	expect_ok(t, path, "mkdir", "/P/Child")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(30)), "/P/Child/F")
	expect_ok(t, path, "mkdir", "/Q")
	expect_ok(t, path, "rename", "/P/Child", "/C2")
	image := read_image(path)
	child := SECTOR_BYTES * (first_data() + 1)
	testing.expect_value(t, u32_at(image, root_byte() + 128 + 48), v3().data_start + 1)
	testing.expect_value(t, u32_at(image, child + 64 + 48), 0)
	testing.expect_value(t, u32_at(image, child + 64 + 44), 0)
	testing.expect_value(t, listing(t, path, "/C2"), "F\t30\t3\n")
	expect_ok(t, path, "rename", "/C2", "/Q/Deeper")
	testing.expect_value(t, u32_at(read_image(path), child + 64 + 48), first_data() + 3)
	testing.expect_value(t, listing(t, path, "/Q"), "Deeper/\t<DIR>\t6\n")
	testing.expect_value(t, listing(t, path, "/P"), "")
}

@(test)
rename_into_a_full_subdirectory_grows_it :: proc(t: ^testing.T) {
	path := new_image(t, "rngrow.img")
	empty := host_file(t, "empty.bin", pattern(0))
	expect_ok(t, path, "mkdir", "/D")
	for i in 0 ..< 6 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/D/E%d", i))
	}
	expect_ok(t, path, "put", empty, "/X")
	expect_ok(t, path, "rename", "/X", "/D/X")
	image := read_image(path)
	testing.expect_value(t, table_entry(image, first_data()), first_data() + 1)
	testing.expect_value(t, string(image[SECTOR_BYTES * (first_data() + 1):][:2]), "X\x00")
	testing.expect_value(t, counter_of(path), 9)
}

@(test)
rename_failures_change_nothing :: proc(t: ^testing.T) {
	path := new_image(t, "rnfail.img")
	source := host_file(t, "in.bin", pattern(10))
	expect_ok(t, path, "mkdir", "/D")
	expect_ok(t, path, "mkdir", "/D/E")
	expect_ok(t, path, "put", source, "/F")
	expect_ok(t, path, "put", source, "/D/G")
	expect_rejected(t, .Error, "exists", path, "rename", "/F", "/D/g")
	expect_rejected(t, .Error, "exists", path, "rename", "/F", "/D")
	expect_rejected(t, .Error, "into itself", path, "rename", "/D", "/D/X")
	expect_rejected(t, .Error, "into itself", path, "rename", "/d", "/D/E/X")
	expect_rejected(t, .Error, "not found", path, "rename", "/NOPE", "/X")
	expect_rejected(t, .Error, "not found", path, "rename", "/F", "/NOPE/X")
	expect_rejected(t, .Error, "not a directory", path, "rename", "/D/G", "/F/X")
	expect_rejected(t, .Error, "root", path, "rename", "/", "/X")
	expect_rejected(t, .Error, "name", path, "rename", "/F", "/D/..")
	expect_rejected(t, .Error, "name", path, "rename", "/F", "/")
	expect_rejected(t, .Error, "name", path, "rename", "/F", fmt.tprintf("/%sx", NAME_40))
	expect_rejected(t, .Error, "too long", path, "rename", "/F", deep_path("/Z", PATH_DEPTH + 1))
	testing.expect_value(t, counter_of(path), 4)
}

@(test)
rename_into_a_full_root_or_with_an_exhausted_counter_fails :: proc(t: ^testing.T) {
	path := new_image(t, "rnroot.img")
	empty := host_file(t, "empty.bin", pattern(0))
	expect_ok(t, path, "mkdir", "/D")
	expect_ok(t, path, "put", empty, "/D/F")
	for i in 0 ..< 255 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/R%d", i))
	}
	expect_rejected(t, .Error, "full", path, "rename", "/D/F", "/F")
	image := slice.clone(read_image(path), context.temp_allocator)
	image[32], image[33], image[34], image[35] = 0xFF, 0xFF, 0xFF, 0xFF
	exhausted := host_file(t, "rnexhausted.img", image)
	expect_rejected(t, .Error, "exhausted", exhausted, "rename", "/R0", "/D/R0")
}

@(test)
rename_needs_two_paths :: proc(t: ^testing.T) {
	path := new_image(t, "rnusage.img")
	failure, _, _ := cli(path, "rename", "/A")
	testing.expect_value(t, failure, Failure.Usage)
}

@(test)
renaming_a_directory_with_a_corrupt_chain_is_refused :: proc(t: ^testing.T) {
	path := new_image(t, "rncorrupt.img")
	expect_ok(t, path, "mkdir", "/D")
	image := slice.clone(read_image(path), context.temp_allocator)
	image[root_byte() + 48] = 5
	expect_rejected(t, .Error, "corrupt", host_file(t, "rncorrupt2.img", image), "rename", "/D", "/E")
	image[root_byte() + 48], image[root_byte() + 49] = 0x00, 0x80
	expect_rejected(t, .Error, "corrupt", host_file(t, "rncorrupt3.img", image), "rename", "/D", "/E")
}

@(test)
a_case_only_rename_rewrites_the_entry_in_place :: proc(t: ^testing.T) {
	path := new_image(t, "rncase.img")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(700)), "/Readme")
	expect_ok(t, path, "mkdir", "/dir")
	expect_ok(t, path, "mkdir", "/dir/sub")
	before := slice.clone(read_image(path), context.temp_allocator)
	expect_ok(t, path, "rename", "/readme", "/README")
	expect_ok(t, path, "rename", "/DIR/SUB", "/dir/Sub")
	image := read_image(path)
	testing.expect_value(t, string(image[root_byte():][:7]), "README\x00")
	testing.expect_value(t, u32_at(image, root_byte() + 44), 4)
	testing.expect_value(t, counter_of(path), 5)
	testing.expect_value(t, listing(t, path, "/dir"), "Sub/\t<DIR>\t5\n")
	// Nothing is allocated, no slot moves and no .. changes: only the names, stamps and counter.
	table := root_byte()
	testing.expect(t, slice.equal(image[512:table], before[512:table]))
	testing.expect_value(t, image[root_byte() + 64], 'd')
	moved := SECTOR_BYTES * (first_data() + 3)
	testing.expect(t, slice.equal(image[moved:][:512], before[moved:][:512]))
}

// deep_path is base followed by /D1 ... /Dn-1, n names in all.
deep_path :: proc(base: string, names: int) -> string {
	b: strings.Builder
	strings.builder_init(&b, context.temp_allocator)
	strings.write_string(&b, base)
	for i in 1 ..< names {
		fmt.sbprintf(&b, "/D%d", i)
	}
	return strings.to_string(b)
}

make_chain :: proc(t: ^testing.T, path, base: string, names: int) {
	for n in 1 ..= names {
		expect_ok(t, path, "mkdir", deep_path(base, n))
	}
}

@(test)
a_rename_that_puts_entries_past_16_names_is_refused :: proc(t: ^testing.T) {
	path := new_image(t, "rndeep.img")
	// /L holds 7 levels below it and a file under the deepest: 8 names below /L.
	make_chain(t, path, "/L", 8)
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(1)), fmt.tprintf("%s/F", deep_path("/L", 8)))
	make_chain(t, path, "/M", 8)
	target := fmt.tprintf("%s/L", deep_path("/M", 8))
	expect_rejected(t, .Error, "too long", path, "rename", "/L", target)
	// Without the file the deepest entry has exactly 16 names.
	expect_ok(t, path, "rm", fmt.tprintf("%s/F", deep_path("/L", 8)))
	expect_ok(t, path, "rename", "/L", target)
	expect_ok(t, path, "ls", fmt.tprintf("%s/D7", deep_path(target, 7)))
}

@(test)
a_rename_that_puts_entries_past_255_bytes_is_refused :: proc(t: ^testing.T) {
	path := new_image(t, "rnlong.img")
	// /P and six 40-byte names make 248 bytes, and /F23456 under them makes exactly 255.
	deep := "/P"
	expect_ok(t, path, "mkdir", deep)
	for _ in 0 ..< 6 {
		deep = fmt.tprintf("%s/%s", deep, NAME_40)
		expect_ok(t, path, "mkdir", deep)
	}
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(1)), fmt.tprintf("%s/F23456", deep))
	expect_rejected(t, .Error, "too long", path, "rename", "/P", "/PQ")
	expect_ok(t, path, "rename", "/P", "/Q")
	// The file itself cannot take a longer name either.
	file := fmt.tprintf("/Q%s/F23456", deep[2:])
	expect_ok(t, path, "ls", file[:len(file) - 7])
	expect_rejected(t, .Error, "too long", path, "rename", file, fmt.tprintf("%s7", file))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
