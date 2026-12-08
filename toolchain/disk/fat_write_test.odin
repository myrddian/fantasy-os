/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"
import "core:fmt"
import "core:slice"
import "core:testing"


// entry_of reads the cluster and size fields of a root slot straight from the image bytes.
entry_of :: proc(image: []byte, slot: int) -> (cluster, size: int) {
	first, _ := endian.get_u32(image[root_byte() + 64 * slot + 48:][:4], .Little)
	bytes, _ := endian.get_u32(image[root_byte() + 64 * slot + 52:][:4], .Little)
	return int(first), int(bytes)
}

table_entry :: proc(image: []byte, cluster: int) -> int {
	value, _ := endian.get_u16(image[table_byte() + 2 * cluster:][:2], .Little)
	return int(value)
}

get_file :: proc(t: ^testing.T, image, path: string) -> []byte {
	target := scratch_path(t, "got.bin")
	expect_ok(t, image, "get", path, target)
	return read_image(target)
}

@(test)
write_creates_a_file_like_put :: proc(t: ^testing.T) {
	by_put := new_image(t, "wput.img")
	by_write := new_image(t, "wwrite.img")
	source := host_file(t, "in.bin", pattern(1300))
	expect_ok(t, by_put, "put", source, "/NEW.BIN")
	expect_ok(t, by_write, "write", source, "/NEW.BIN")
	testing.expect(t, slice.equal(read_image(by_put), read_image(by_write)))
}

@(test)
write_replaces_a_file_in_its_slot_and_frees_the_old_chain_last :: proc(t: ^testing.T) {
	path := new_image(t, "wover.img")
	expect_ok(t, path, "put", host_file(t, "a.bin", pattern(1000)), "/A.BIN")
	expect_ok(t, path, "put", host_file(t, "b.bin", pattern(10)), "/B.BIN")
	before := read_image(path)
	testing.expect_value(t, table_entry(before, first_data() + 2), CHAIN_END)
	data := pattern(1500)
	expect_ok(t, path, "write", host_file(t, "c.bin", data), "/a.bin")
	image := read_image(path)
	// A held data clusters 0-1 and B held 2, so the new chain is the lowest three free: 3-5.
	cluster, size := entry_of(image, 0)
	testing.expect_value(t, cluster, first_data() + 3)
	testing.expect_value(t, size, 1500)
	testing.expect_value(t, table_entry(image, first_data()), FREE)
	testing.expect_value(t, table_entry(image, first_data() + 1), FREE)
	testing.expect_value(t, table_entry(image, first_data() + 3), first_data() + 4)
	testing.expect_value(t, table_entry(image, first_data() + 5), CHAIN_END)
	cluster, size = entry_of(image, 1)
	testing.expect_value(t, cluster, first_data() + 2)
	testing.expect_value(t, size, 10)
	testing.expect(t, slice.equal(get_file(t, path, "/A.BIN"), data))
	// The freed clusters come back first, so a second write alternates: data clusters 0, 1 and 6.
	expect_ok(t, path, "write", host_file(t, "d.bin", data), "/A.BIN")
	cluster, _ = entry_of(read_image(path), 0)
	testing.expect_value(t, cluster, first_data())
	testing.expect_value(t, table_entry(read_image(path), first_data() + 1), first_data() + 6)
}

@(test)
write_can_empty_and_refill_a_file :: proc(t: ^testing.T) {
	path := new_image(t, "wempty.img")
	expect_ok(t, path, "put", host_file(t, "a.bin", pattern(600)), "/A.BIN")
	expect_ok(t, path, "write", host_file(t, "empty.bin", pattern(0)), "/A.BIN")
	cluster, size := entry_of(read_image(path), 0)
	testing.expect_value(t, cluster, 0)
	testing.expect_value(t, size, 0)
	testing.expect_value(t, table_entry(read_image(path), first_data()), FREE)
	expect_ok(t, path, "write", host_file(t, "b.bin", pattern(5)), "/A.BIN")
	testing.expect(t, slice.equal(get_file(t, path, "/A.BIN"), pattern(5)))
}

@(test)
append_across_a_cluster_boundary_matches_a_single_put :: proc(t: ^testing.T) {
	grown := new_image(t, "agrow.img")
	whole := new_image(t, "awhole.img")
	data := pattern(1700)
	expect_ok(t, grown, "put", host_file(t, "head.bin", data[:500]), "/F.BIN")
	expect_ok(t, grown, "append", host_file(t, "tail.bin", data[500:]), "/F.BIN")
	expect_ok(t, whole, "put", host_file(t, "all.bin", data), "/F.BIN")
	testing.expect(t, slice.equal(get_file(t, grown, "/F.BIN"), data))
	// The append took a second stamp, the single put only one: otherwise the images are equal.
	appended := slice.clone(read_image(grown), context.temp_allocator)
	testing.expect_value(t, u32_at(appended, 32), 2)
	testing.expect_value(t, u32_at(appended, root_byte() + 44), 2)
	appended[32], appended[root_byte() + 44] = 1, 1
	testing.expect(t, slice.equal(appended, read_image(whole)))
}

@(test)
append_fills_the_last_cluster_before_taking_a_new_one :: proc(t: ^testing.T) {
	path := new_image(t, "apart.img")
	data := pattern(520)
	expect_ok(t, path, "put", host_file(t, "head.bin", data[:500]), "/F.BIN")
	expect_ok(t, path, "append", host_file(t, "tail.bin", data[500:510]), "/F.BIN")
	image := read_image(path)
	testing.expect_value(t, table_entry(image, first_data()), CHAIN_END)
	_, size := entry_of(image, 0)
	testing.expect_value(t, size, 510)
	expect_ok(t, path, "append", host_file(t, "rest.bin", data[510:]), "/F.BIN")
	image = read_image(path)
	testing.expect_value(t, table_entry(image, first_data()), first_data() + 1)
	testing.expect_value(t, table_entry(image, first_data() + 1), CHAIN_END)
	testing.expect(t, slice.equal(get_file(t, path, "/F.BIN"), data))
}

@(test)
append_to_an_empty_or_missing_file_is_a_write :: proc(t: ^testing.T) {
	path := new_image(t, "aempty.img")
	expect_ok(t, path, "append", host_file(t, "a.bin", pattern(700)), "/NEW.BIN")
	testing.expect(t, slice.equal(get_file(t, path, "/NEW.BIN"), pattern(700)))
	expect_ok(t, path, "write", host_file(t, "empty.bin", pattern(0)), "/E.BIN")
	expect_ok(t, path, "append", host_file(t, "b.bin", pattern(40)), "/E.BIN")
	testing.expect(t, slice.equal(get_file(t, path, "/E.BIN"), pattern(40)))
}

@(test)
appending_nothing_changes_nothing :: proc(t: ^testing.T) {
	path := new_image(t, "azero.img")
	expect_ok(t, path, "put", host_file(t, "a.bin", pattern(512)), "/F.BIN")
	before := slice.clone(read_image(path), context.temp_allocator)
	expect_ok(t, path, "append", host_file(t, "empty.bin", pattern(0)), "/F.BIN")
	testing.expect(t, slice.equal(read_image(path), before))
	expect_ok(t, path, "append", host_file(t, "empty.bin", pattern(0)), "/F.BIN")
	testing.expect(t, slice.equal(read_image(path), before))
}

@(test)
write_and_append_on_a_full_disk_change_nothing :: proc(t: ^testing.T) {
	path := new_image(t, "wfull.img")
	free_bytes := data_clusters() * 512
	expect_ok(t, path, "put", host_file(t, "exact.bin", pattern(free_bytes)), "/EXACT.BIN")
	one := host_file(t, "one.bin", pattern(1))
	expect_rejected(t, .Error, "space", path, "write", one, "/NEW.BIN")
	// A same-size rewrite needs the new chain while the old one is still held.
	expect_rejected(t, .Error, "space", path, "write", host_file(t, "same.bin", pattern(free_bytes)), "/EXACT.BIN")
	// The last cluster is full, so one more byte needs a new cluster.
	expect_rejected(t, .Error, "space", path, "append", one, "/EXACT.BIN")
	expect_rejected(t, .Error, "space", path, "write", one, "/EXACT.BIN")
}

@(test)
append_stays_in_the_last_cluster_on_a_full_disk :: proc(t: ^testing.T) {
	path := new_image(t, "afull.img")
	free_bytes := data_clusters() * 512 - 10
	expect_ok(t, path, "put", host_file(t, "exact.bin", pattern(free_bytes)), "/EXACT.BIN")
	expect_ok(t, path, "append", host_file(t, "ten.bin", pattern(10)), "/EXACT.BIN")
	expect_rejected(t, .Error, "space", path, "append", host_file(t, "one.bin", pattern(1)), "/EXACT.BIN")
}

@(test)
write_and_append_reject_directories_and_bad_paths :: proc(t: ^testing.T) {
	path := new_image(t, "wbad.img")
	source := host_file(t, "in.bin", pattern(10))
	expect_ok(t, path, "mkdir", "/DIR")
	expect_rejected(t, .Error, "is a directory", path, "write", source, "/DIR")
	expect_rejected(t, .Error, "is a directory", path, "append", source, "/DIR")
	expect_rejected(t, .Error, "not found", path, "write", source, "/NOPE/X.TXT")
	expect_rejected(t, .Error, "name", path, "append", source, fmt.tprintf("/%sx", NAME_40))
	expect_rejected(t, .Error, "host", path, "write", scratch_path(t, "missing.bin"), "/NEW.TXT")
	failure, _, _ := cli(path, "write", source)
	testing.expect_value(t, failure, Failure.Usage)
	failure, _, _ = cli(path, "append", source)
	testing.expect_value(t, failure, Failure.Usage)
}

@(test)
write_reports_a_corrupt_old_chain_without_changing_the_image :: proc(t: ^testing.T) {
	path := new_image(t, "wcorrupt.img")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(1500)), "/F.BIN")
	image := slice.clone(read_image(path), context.temp_allocator)
	set_table(image, v3().data_start + 1, u16(v3().data_start))
	loop := host_file(t, "loop.img", image)
	source := host_file(t, "one.bin", pattern(1))
	expect_rejected(t, .Error, "corrupt", loop, "write", source, "/F.BIN")
	expect_rejected(t, .Error, "corrupt", loop, "append", source, "/F.BIN")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
