/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"
import "core:fmt"
import "core:os"
import "core:slice"
import "core:strings"
import "core:sync"
import "core:testing"

SCRATCH :: "build/disk-scratch"

// Tests run in parallel, so each thread keeps its own scratch files. Each path is removed when
// its test ends, failed expectations included; a test that dies on an assertion or a signal
// never reaches its cleanups, so its files stay for the next look.
scratch_path :: proc(t: ^testing.T, name: string) -> string {
	os.make_directory_all(SCRATCH)
	path := fmt.tprintf("%s/%d-%s", SCRATCH, sync.current_thread_id(), name)
	owned := new(string)
	owned^ = strings.clone(path)
	testing.cleanup(t, remove_scratch, owned)
	return path
}

// remove_scratch is scratch_path's cleanup: it removes one scratch file, if it exists.
remove_scratch :: proc(data: rawptr) {
	owned := (^string)(data)
	os.remove(owned^)
	delete(owned^)
	free(owned)
}

// Runs one command line against the image file and returns its failure, message and output.
cli :: proc(args: ..string) -> (Failure, string, string) {
	out: strings.Builder
	strings.builder_init(&out, context.temp_allocator)
	failure, message := run(args, &out)
	return failure, message, strings.to_string(out)
}

new_image :: proc(t: ^testing.T, name: string) -> string {
	path := scratch_path(t, name)
	failure, _, _ := cli(path, "format")
	assert(failure == .None)
	return path
}

pattern :: proc(size: int) -> []byte {
	data := make([]byte, size, context.temp_allocator)
	for i in 0 ..< size {
		data[i] = byte((i * 7 + i / 251) & 0xFF)
	}
	return data
}

host_file :: proc(t: ^testing.T, name: string, data: []byte) -> string {
	path := scratch_path(t, name)
	assert(os.write_entire_file(path, data) == nil)
	return path
}

read_image :: proc(path: string) -> []byte {
	data, error := os.read_entire_file(path, context.temp_allocator)
	assert(error == nil)
	return data
}

// set_table writes the table entry of a cluster in an image's bytes.
set_table :: proc(image: []byte, cluster: int, value: u16) {
	endian.put_u16(image[table_byte() + 2 * cluster:][:2], .Little, value)
}

expect_ok :: proc(t: ^testing.T, args: ..string) -> string {
	failure, message, out := cli(..args)
	testing.expectf(t, failure == .None, "%v failed: %s", args, message)
	return out
}

@(test)
format_makes_an_empty_32_mib_v3_image :: proc(t: ^testing.T) {
	path := new_image(t, "format.img")
	image := read_image(path)
	testing.expect_value(t, len(image), 32 * 1024 * 1024)
	testing.expect(t, slice.equal(image[0:8], []byte{0x43, 0x33, 0x32, 0x46, 3, 0, 0, 0}))
	// Total sectors, the table's start and size, the root's start and size and the data start.
	for want, index in geometry_words(v3()) {
		testing.expect_value(t, u32_at(image, 8 + 4 * index), want)
	}
	for cluster in 0 ..< FORMAT_SECTORS {
		reserved := cluster < first_data() || cluster >= v3().data_end
		testing.expectf(t, table_entry(image, cluster) == (RESERVED if reserved else FREE), "entry %d", cluster)
	}
	testing.expect(t, expect_ok(t, path, "ls", "/") == "")
}

@(test)
files_round_trip_at_every_boundary :: proc(t: ^testing.T) {
	path := new_image(t, "roundtrip.img")
	for size in ([]int{0, 1, 512, 513, 100000}) {
		data := pattern(size)
		source := host_file(t, "in.bin", data)
		name := fmt.tprintf("/F%d.BIN", size)
		expect_ok(t, path, "put", source, name)
		target := scratch_path(t, "out.bin")
		expect_ok(t, path, "get", name, target)
		testing.expectf(t, slice.equal(read_image(target), data), "size %d differs", size)
	}
	listing := expect_ok(t, path, "ls", "/")
	testing.expect(t, strings.contains(listing, "F513.BIN\t513\n"))
}

@(test)
names_are_stored_as_written_and_match_any_case :: proc(t: ^testing.T) {
	path := new_image(t, "case.img")
	source := host_file(t, "in.bin", pattern(10))
	expect_ok(t, path, "put", source, "/readme.txt")
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "readme.txt\t10\n")
	expect_ok(t, path, "get", "/README.txt", scratch_path(t, "out.bin"))
	failure, _, _ := cli(path, "put", source, "/ReadMe.TXT")
	testing.expect_value(t, failure, Failure.Error)
}

@(test)
nested_directories_list_and_hold_files :: proc(t: ^testing.T) {
	path := new_image(t, "nested.img")
	expect_ok(t, path, "mkdir", "/SYS")
	expect_ok(t, path, "mkdir", "/SYS/BIN")
	data := pattern(1500)
	expect_ok(t, path, "put", host_file(t, "in.bin", data), "/SYS/BIN/TOOL.C32")
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "SYS/\t<DIR>\n")
	testing.expect_value(t, expect_ok(t, path, "ls", "/sys"), "BIN/\t<DIR>\n")
	testing.expect_value(t, expect_ok(t, path, "ls", "/SYS/BIN"), "TOOL.C32\t1500\n")
	testing.expect_value(t, expect_ok(t, path, "ls", "/SYS/BIN/../BIN/."), "TOOL.C32\t1500\n")
	target := scratch_path(t, "out.bin")
	expect_ok(t, path, "get", "/SYS/BIN/TOOL.C32", target)
	testing.expect(t, slice.equal(read_image(target), data))
}

@(test)
subdirectories_have_dot_entries :: proc(t: ^testing.T) {
	path := new_image(t, "dots.img")
	expect_ok(t, path, "mkdir", "/A")
	expect_ok(t, path, "mkdir", "/A/B")
	image := read_image(path)
	a := u32_at(image, root_byte() + 48)
	testing.expect_value(t, a, v3().data_start)
	dir := image[512 * a:][:192]
	testing.expect(t, slice.equal(dir[0:2], transmute([]byte)string(".\x00")))
	testing.expect_value(t, dir[40], ATTRIBUTE_DIRECTORY)
	testing.expect_value(t, u32_at(dir, 48), a)
	testing.expect(t, slice.equal(dir[64:67], transmute([]byte)string("..\x00")))
	testing.expect_value(t, dir[64 + 40], ATTRIBUTE_DIRECTORY)
	testing.expect_value(t, u32_at(dir, 64 + 48), 0)
	b := u32_at(dir, 128 + 48)
	testing.expect_value(t, b, v3().data_start + 1)
	testing.expect_value(t, u32_at(image, 512 * b + 64 + 48), a)
}

@(test)
rm_frees_the_chain_and_refilling_reuses_it :: proc(t: ^testing.T) {
	path := new_image(t, "rm.img")
	fresh := slice.clone(read_image(path), context.temp_allocator)
	source := host_file(t, "in.bin", pattern(100000))
	expect_ok(t, path, "put", source, "/BIG.BIN")
	with_file := slice.clone(read_image(path), context.temp_allocator)
	expect_ok(t, path, "rm", "/BIG.BIN")
	after := read_image(path)
	table := after[512:512 + 2 * FORMAT_SECTORS]
	testing.expect(t, slice.equal(table, fresh[512:512 + 2 * FORMAT_SECTORS]))
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "")
	expect_ok(t, path, "put", source, "/BIG.BIN")
	// The refill differs only in the counter and the entry's stamp, which are 2 instead of 1.
	refilled := slice.clone(read_image(path), context.temp_allocator)
	testing.expect_value(t, u32_at(refilled, 32), 2)
	testing.expect_value(t, u32_at(refilled, root_byte() + 44), 2)
	refilled[32], refilled[root_byte() + 44] = 1, 1
	testing.expect(t, slice.equal(refilled, with_file))
}

@(test)
rm_removes_an_empty_directory :: proc(t: ^testing.T) {
	path := new_image(t, "rmdir.img")
	expect_ok(t, path, "mkdir", "/D")
	expect_ok(t, path, "rm", "/D")
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "")
	expect_ok(t, path, "mkdir", "/E")
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "E/\t<DIR>\n")
}

// A failing command must exit with the expected failure and leave the file byte-identical.
expect_rejected :: proc(t: ^testing.T, want: Failure, text: string, args: ..string) {
	path := args[0]
	before := slice.clone(read_image(path), context.temp_allocator)
	failure, message, _ := cli(..args)
	testing.expectf(t, failure == want, "%v: failure %v", args, failure)
	testing.expectf(t, strings.contains(message, text), "%v: message %q lacks %q", args, message, text)
	testing.expectf(t, slice.equal(read_image(path), before), "%v changed the image", args)
}

@(test)
errors_leave_the_image_byte_identical :: proc(t: ^testing.T) {
	path := new_image(t, "errors.img")
	source := host_file(t, "in.bin", pattern(2000))
	expect_ok(t, path, "mkdir", "/DIR")
	expect_ok(t, path, "put", source, "/DIR/FILE.TXT")
	expect_ok(t, path, "put", source, "/ONE.TXT")
	expect_rejected(t, .Error, "name", path, "put", source, fmt.tprintf("/%sx", NAME_40))
	expect_rejected(t, .Error, "name", path, "put", source, "/BAD\x7FNAME.TXT")
	expect_rejected(t, .Error, "name", path, "mkdir", fmt.tprintf("/DIR/%sx", NAME_40))
	expect_rejected(t, .Error, "not found", path, "put", source, "/NOPE/X.TXT")
	expect_rejected(t, .Error, "not found", path, "ls", "/NOPE")
	expect_rejected(t, .Error, "not found", path, "get", "/NOPE.TXT", scratch_path(t, "x.bin"))
	expect_rejected(t, .Error, "not found", path, "rm", "/NOPE.TXT")
	expect_rejected(t, .Error, "exists", path, "mkdir", "/DIR")
	expect_rejected(t, .Error, "exists", path, "put", source, "/ONE.TXT")
	expect_rejected(t, .Error, "not empty", path, "rm", "/DIR")
	expect_rejected(t, .Error, "root", path, "rm", "/")
	expect_rejected(t, .Error, "not a directory", path, "ls", "/ONE.TXT")
	expect_rejected(t, .Error, "not a directory", path, "put", source, "/ONE.TXT/X.TXT")
	expect_rejected(t, .Error, "is a directory", path, "get", "/DIR", scratch_path(t, "x.bin"))
	expect_rejected(t, .Error, "path", path, "put", source, "ONE2.TXT")
	expect_rejected(t, .Error, "path", path, "ls", "/DIR/")
	expect_rejected(t, .Error, "host", path, "put", scratch_path(t, "missing.bin"), "/NEW.TXT")
}

@(test)
a_full_disk_and_oversize_files_are_rejected :: proc(t: ^testing.T) {
	path := new_image(t, "full.img")
	free_bytes := data_clusters() * 512
	too_big := host_file(t, "big.bin", pattern(free_bytes + 1))
	expect_rejected(t, .Error, "space", path, "put", too_big, "/BIG.BIN")
	exact := host_file(t, "exact.bin", pattern(free_bytes))
	expect_ok(t, path, "put", exact, "/EXACT.BIN")
	// The file ends on the last data cluster, and the sectors above it stay reserved.
	image := read_image(path)
	testing.expect_value(t, table_entry(image, v3().data_end - 1), CHAIN_END)
	for cluster in v3().data_end ..< FORMAT_SECTORS {
		testing.expect_value(t, table_entry(image, cluster), RESERVED)
	}
	one := host_file(t, "one.bin", pattern(1))
	expect_rejected(t, .Error, "space", path, "put", one, "/ONE.BIN")
	expect_rejected(t, .Error, "space", path, "mkdir", "/D")
	empty := host_file(t, "empty.bin", pattern(0))
	expect_ok(t, path, "put", empty, "/EMPTY.BIN")
	target := scratch_path(t, "exact.out")
	expect_ok(t, path, "get", "/EXACT.BIN", target)
	testing.expect(t, slice.equal(read_image(target), pattern(free_bytes)))
}

@(test)
a_subdirectory_grows_past_one_cluster :: proc(t: ^testing.T) {
	path := new_image(t, "grow.img")
	expect_ok(t, path, "mkdir", "/D")
	empty := host_file(t, "empty.bin", pattern(0))
	for i in 0 ..< 40 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/D/F%d.TXT", i))
	}
	listing := expect_ok(t, path, "ls", "/D")
	testing.expect_value(t, strings.count(listing, "\n"), 40)
	expect_ok(t, path, "rm", "/D/F3.TXT")
	expect_ok(t, path, "put", empty, "/D/NEW.TXT")
	listing = expect_ok(t, path, "ls", "/D")
	testing.expect(t, strings.has_prefix(listing, "F0.TXT\t0\nF1.TXT\t0\nF2.TXT\t0\nNEW.TXT\t0\nF4.TXT"))
}

@(test)
bad_images_and_command_lines_are_refused :: proc(t: ^testing.T) {
	failure, _, _ := cli()
	testing.expect_value(t, failure, Failure.Usage)
	failure, _, _ = cli("x.img", "frobnicate")
	testing.expect_value(t, failure, Failure.Usage)
	path := new_image(t, "usage.img")
	failure, _, _ = cli(path, "ls")
	testing.expect_value(t, failure, Failure.Usage)
	failure, _, _ = cli(path, "put", "a")
	testing.expect_value(t, failure, Failure.Usage)

	short := host_file(t, "short.img", pattern(4096))
	expect_rejected(t, .Error, fmt.tprintf("must be %d bytes (32 MiB)", IMAGE_BYTES), short, "ls", "/")
	broken := slice.clone(read_image(path), context.temp_allocator)
	broken[0] = 0
	bad_magic := host_file(t, "magic.img", broken)
	expect_rejected(t, .Error, "boot block", bad_magic, "ls", "/")
	missing := scratch_path(t, "absent.img")
	os.remove(missing)
	failure, _, _ = cli(missing, "ls", "/")
	testing.expect_value(t, failure, Failure.Error)
}

@(test)
a_corrupt_chain_is_reported :: proc(t: ^testing.T) {
	path := new_image(t, "corrupt.img")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(1500)), "/F.BIN")
	image := slice.clone(read_image(path), context.temp_allocator)
	// Point the chain of the file back at its first cluster.
	set_table(image, v3().data_start + 1, u16(v3().data_start))
	loop := host_file(t, "loop.img", image)
	expect_rejected(t, .Error, "corrupt", loop, "get", "/F.BIN", scratch_path(t, "x.bin"))
}

@(test)
non_ascii_names_are_rejected :: proc(t: ^testing.T) {
	path := new_image(t, "ascii.img")
	source := host_file(t, "in.bin", pattern(1))
	expect_rejected(t, .Error, "name", path, "put", source, "/\u017Fx.TXT")
	expect_rejected(t, .Error, "name", path, "mkdir", "/\u0131")
	expect_rejected(t, .Error, "name", path, "ls", "/\u00E9")
}


// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
