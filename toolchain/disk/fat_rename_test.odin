package disk

import "core:fmt"
import "core:slice"
import "core:testing"

@(test)
rename_moves_a_file_across_directories_with_a_fresh_stamp :: proc(t: ^testing.T) {
	path := new_image("rnfile.img")
	data := pattern(700)
	expect_ok(t, path, "put", host_file("in.bin", data), "/Old.txt")
	expect_ok(t, path, "mkdir", "/D")
	expect_ok(t, path, "rename", "/old.TXT", "/d/Moved.Txt")
	testing.expect_value(t, counter_of(path), 3)
	testing.expect_value(t, listing(t, path, "/"), "D/\t<DIR>\t2\n")
	testing.expect_value(t, listing(t, path, "/D"), "Moved.Txt\t700\t3\n")
	testing.expect(t, slice.equal(get_file(t, path, "/D/MOVED.TXT"), data))
	// The old slot is marked deleted and keeps its other bytes, stamp included.
	image := read_image(path)
	testing.expect_value(t, image[V2_ROOT], DELETED)
	testing.expect_value(t, string(image[V2_ROOT + 1:][:6]), "ld.txt")
	testing.expect_value(t, u32_at(image, V2_ROOT + 44), 1)
	testing.expect_value(t, u32_at(image, V2_ROOT + 48), 97)
}

@(test)
rename_within_a_directory_adds_the_new_entry_before_deleting_the_old :: proc(t: ^testing.T) {
	path := new_image("rnsame.img")
	expect_ok(t, path, "put", host_file("in.bin", pattern(10)), "/A")
	expect_ok(t, path, "put", host_file("in.bin", pattern(10)), "/B")
	expect_ok(t, path, "rename", "/A", "/C")
	testing.expect_value(t, listing(t, path, "/"), "B\t10\t2\nC\t10\t3\n")
	image := read_image(path)
	testing.expect_value(t, image[V2_ROOT], DELETED)
	testing.expect_value(t, string(image[V2_ROOT + 128:][:2]), "C\x00")
}

@(test)
renaming_a_directory_repoints_its_dot_dot :: proc(t: ^testing.T) {
	path := new_image("rndir.img")
	expect_ok(t, path, "mkdir", "/P")
	expect_ok(t, path, "mkdir", "/P/Child")
	expect_ok(t, path, "put", host_file("in.bin", pattern(30)), "/P/Child/F")
	expect_ok(t, path, "mkdir", "/Q")
	expect_ok(t, path, "rename", "/P/Child", "/C2")
	image := read_image(path)
	child := SECTOR_BYTES * 98
	testing.expect_value(t, u32_at(image, V2_ROOT + 128 + 48), 98)
	testing.expect_value(t, u32_at(image, child + 64 + 48), 0)
	testing.expect_value(t, u32_at(image, child + 64 + 44), 0)
	testing.expect_value(t, listing(t, path, "/C2"), "F\t30\t3\n")
	expect_ok(t, path, "rename", "/C2", "/Q/Deeper")
	testing.expect_value(t, u32_at(read_image(path), child + 64 + 48), 100)
	testing.expect_value(t, listing(t, path, "/Q"), "Deeper/\t<DIR>\t6\n")
	testing.expect_value(t, listing(t, path, "/P"), "")
}

@(test)
rename_into_a_full_subdirectory_grows_it :: proc(t: ^testing.T) {
	path := new_image("rngrow.img")
	empty := host_file("empty.bin", pattern(0))
	expect_ok(t, path, "mkdir", "/D")
	for i in 0 ..< 6 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/D/E%d", i))
	}
	expect_ok(t, path, "put", empty, "/X")
	expect_ok(t, path, "rename", "/X", "/D/X")
	image := read_image(path)
	testing.expect_value(t, table_entry(image, 97), 98)
	testing.expect_value(t, string(image[SECTOR_BYTES * 98:][:2]), "X\x00")
	testing.expect_value(t, counter_of(path), 9)
}

@(test)
rename_failures_change_nothing :: proc(t: ^testing.T) {
	path := new_image("rnfail.img")
	source := host_file("in.bin", pattern(10))
	expect_ok(t, path, "mkdir", "/D")
	expect_ok(t, path, "mkdir", "/D/E")
	expect_ok(t, path, "put", source, "/F")
	expect_ok(t, path, "put", source, "/D/G")
	expect_rejected(t, .Error, "exists", path, "rename", "/F", "/D/g")
	expect_rejected(t, .Error, "exists", path, "rename", "/F", "/f")
	expect_rejected(t, .Error, "exists", path, "rename", "/D", "/D")
	expect_rejected(t, .Error, "into itself", path, "rename", "/D", "/D/X")
	expect_rejected(t, .Error, "into itself", path, "rename", "/d", "/D/E/X")
	expect_rejected(t, .Error, "not found", path, "rename", "/NOPE", "/X")
	expect_rejected(t, .Error, "not found", path, "rename", "/F", "/NOPE/X")
	expect_rejected(t, .Error, "not a directory", path, "rename", "/D/G", "/F/X")
	expect_rejected(t, .Error, "root", path, "rename", "/", "/X")
	expect_rejected(t, .Error, "name", path, "rename", "/F", "/D/..")
	expect_rejected(t, .Error, "name", path, "rename", "/F", "/")
	expect_rejected(t, .Error, "name", path, "rename", "/F", fmt.tprintf("/%sx", NAME_40))
	testing.expect_value(t, counter_of(path), 4)
}

@(test)
rename_into_a_full_root_or_with_an_exhausted_counter_fails :: proc(t: ^testing.T) {
	path := new_image("rnroot.img")
	empty := host_file("empty.bin", pattern(0))
	expect_ok(t, path, "mkdir", "/D")
	expect_ok(t, path, "put", empty, "/D/F")
	for i in 0 ..< 255 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/R%d", i))
	}
	expect_rejected(t, .Error, "full", path, "rename", "/D/F", "/F")
	image := slice.clone(read_image(path), context.temp_allocator)
	image[32], image[33], image[34], image[35] = 0xFF, 0xFF, 0xFF, 0xFF
	exhausted := host_file("rnexhausted.img", image)
	expect_rejected(t, .Error, "exhausted", exhausted, "rename", "/R0", "/D/R0")
}

@(test)
rename_needs_two_paths :: proc(t: ^testing.T) {
	path := new_image("rnusage.img")
	failure, _, _ := cli(path, "rename", "/A")
	testing.expect_value(t, failure, Failure.Usage)
}

@(test)
renaming_a_directory_with_a_corrupt_chain_is_refused :: proc(t: ^testing.T) {
	path := new_image("rncorrupt.img")
	expect_ok(t, path, "mkdir", "/D")
	image := slice.clone(read_image(path), context.temp_allocator)
	image[V2_ROOT + 48] = 5
	expect_rejected(t, .Error, "corrupt", host_file("rncorrupt2.img", image), "rename", "/D", "/E")
	image[V2_ROOT + 48], image[V2_ROOT + 49] = 0x00, 0x80
	expect_rejected(t, .Error, "corrupt", host_file("rncorrupt3.img", image), "rename", "/D", "/E")
}
