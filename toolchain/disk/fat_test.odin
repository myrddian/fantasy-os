package disk

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strings"
import "core:sync"
import "core:testing"

SCRATCH :: "build/disk-scratch"

// Tests run in parallel, so each thread keeps its own scratch files.
scratch_path :: proc(name: string) -> string {
	os.make_directory_all(SCRATCH)
	return fmt.tprintf("%s/%d-%s", SCRATCH, sync.current_thread_id(), name)
}

// Runs one command line against the image file and returns its failure, message and output.
cli :: proc(args: ..string) -> (Failure, string, string) {
	out: strings.Builder
	strings.builder_init(&out, context.temp_allocator)
	failure, message := run(args, &out)
	return failure, message, strings.to_string(out)
}

new_image :: proc(name: string) -> string {
	path := scratch_path(name)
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

host_file :: proc(name: string, data: []byte) -> string {
	path := scratch_path(name)
	assert(os.write_entire_file(path, data) == nil)
	return path
}

read_image :: proc(path: string) -> []byte {
	data, error := os.read_entire_file(path, context.temp_allocator)
	assert(error == nil)
	return data
}

expect_ok :: proc(t: ^testing.T, args: ..string) -> string {
	failure, message, out := cli(..args)
	testing.expectf(t, failure == .None, "%v failed: %s", args, message)
	return out
}

@(test)
format_makes_an_empty_8_mib_image :: proc(t: ^testing.T) {
	path := new_image("format.img")
	image := read_image(path)
	testing.expect_value(t, len(image), 8 * 1024 * 1024)
	testing.expect(t, slice.equal(image[0:8], []byte{0x43, 0x33, 0x32, 0x46, 1, 0, 0, 0}))
	testing.expect_value(t, image[8], 0)
	testing.expect_value(t, image[9], 0x40)
	testing.expect_value(t, image[28], 97)
	testing.expect_value(t, image[512 + 2 * 96], 0xFE)
	testing.expect_value(t, image[512 + 2 * 96 + 1], 0xFF)
	testing.expect_value(t, image[512 + 2 * 97], 0)
	testing.expect(t, expect_ok(t, path, "ls", "/") == "")
}

@(test)
files_round_trip_at_every_boundary :: proc(t: ^testing.T) {
	path := new_image("roundtrip.img")
	for size in ([]int{0, 1, 512, 513, 100000}) {
		data := pattern(size)
		source := host_file("in.bin", data)
		name := fmt.tprintf("/F%d.BIN", size)
		expect_ok(t, path, "put", source, name)
		target := scratch_path("out.bin")
		expect_ok(t, path, "get", name, target)
		testing.expectf(t, slice.equal(read_image(target), data), "size %d differs", size)
	}
	listing := expect_ok(t, path, "ls", "/")
	testing.expect(t, strings.contains(listing, "F513.BIN\t513\n"))
}

@(test)
names_are_stored_uppercase_and_match_any_case :: proc(t: ^testing.T) {
	path := new_image("case.img")
	source := host_file("in.bin", pattern(10))
	expect_ok(t, path, "put", source, "/readme.txt")
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "README.TXT\t10\n")
	expect_ok(t, path, "get", "/README.txt", scratch_path("out.bin"))
	failure, _, _ := cli(path, "put", source, "/ReadMe.TXT")
	testing.expect_value(t, failure, Failure.Error)
}

@(test)
nested_directories_list_and_hold_files :: proc(t: ^testing.T) {
	path := new_image("nested.img")
	expect_ok(t, path, "mkdir", "/SYS")
	expect_ok(t, path, "mkdir", "/SYS/BIN")
	data := pattern(1500)
	expect_ok(t, path, "put", host_file("in.bin", data), "/SYS/BIN/TOOL.C32")
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "SYS/\t<DIR>\n")
	testing.expect_value(t, expect_ok(t, path, "ls", "/sys"), "BIN/\t<DIR>\n")
	testing.expect_value(t, expect_ok(t, path, "ls", "/SYS/BIN"), "TOOL.C32\t1500\n")
	testing.expect_value(t, expect_ok(t, path, "ls", "/SYS/BIN/../BIN/."), "TOOL.C32\t1500\n")
	target := scratch_path("out.bin")
	expect_ok(t, path, "get", "/SYS/BIN/TOOL.C32", target)
	testing.expect(t, slice.equal(read_image(target), data))
}

@(test)
subdirectories_have_dot_entries :: proc(t: ^testing.T) {
	path := new_image("dots.img")
	expect_ok(t, path, "mkdir", "/A")
	expect_ok(t, path, "mkdir", "/A/B")
	image := read_image(path)
	a := int(image[512 * 65 + 26]) | int(image[512 * 65 + 27]) << 8
	testing.expect_value(t, a, 97)
	dir := image[512 * a:][:96]
	testing.expect(t, slice.equal(dir[0:12], transmute([]byte)string(".          \x01")))
	testing.expect_value(t, dir[26], byte(a))
	testing.expect(t, slice.equal(dir[32:44], transmute([]byte)string("..         \x01")))
	testing.expect_value(t, dir[32 + 26], 0)
	b := image[512 * a + 64 + 26]
	testing.expect_value(t, b, 98)
	parent := image[512 * 98 + 32 + 26]
	testing.expect_value(t, parent, byte(a))
}

@(test)
rm_frees_the_chain_and_refilling_reuses_it :: proc(t: ^testing.T) {
	path := new_image("rm.img")
	fresh := slice.clone(read_image(path), context.temp_allocator)
	source := host_file("in.bin", pattern(100000))
	expect_ok(t, path, "put", source, "/BIG.BIN")
	with_file := slice.clone(read_image(path), context.temp_allocator)
	expect_ok(t, path, "rm", "/BIG.BIN")
	after := read_image(path)
	table := after[512:512 + 2 * 16384]
	testing.expect(t, slice.equal(table, fresh[512:512 + 2 * 16384]))
	testing.expect_value(t, expect_ok(t, path, "ls", "/"), "")
	expect_ok(t, path, "put", source, "/BIG.BIN")
	testing.expect(t, slice.equal(read_image(path), with_file))
}

@(test)
rm_removes_an_empty_directory :: proc(t: ^testing.T) {
	path := new_image("rmdir.img")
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
	path := new_image("errors.img")
	source := host_file("in.bin", pattern(2000))
	expect_ok(t, path, "mkdir", "/DIR")
	expect_ok(t, path, "put", source, "/DIR/FILE.TXT")
	expect_ok(t, path, "put", source, "/ONE.TXT")
	expect_rejected(t, .Error, "name", path, "put", source, "/TOOLONGNAME.TXT")
	expect_rejected(t, .Error, "name", path, "put", source, "/A.LONG")
	expect_rejected(t, .Error, "name", path, "put", source, "/BAD NAME.TXT")
	expect_rejected(t, .Error, "name", path, "mkdir", "/A.B.C")
	expect_rejected(t, .Error, "not found", path, "put", source, "/NOPE/X.TXT")
	expect_rejected(t, .Error, "not found", path, "ls", "/NOPE")
	expect_rejected(t, .Error, "not found", path, "get", "/NOPE.TXT", scratch_path("x.bin"))
	expect_rejected(t, .Error, "not found", path, "rm", "/NOPE.TXT")
	expect_rejected(t, .Error, "exists", path, "mkdir", "/DIR")
	expect_rejected(t, .Error, "exists", path, "put", source, "/ONE.TXT")
	expect_rejected(t, .Error, "not empty", path, "rm", "/DIR")
	expect_rejected(t, .Error, "root", path, "rm", "/")
	expect_rejected(t, .Error, "not a directory", path, "ls", "/ONE.TXT")
	expect_rejected(t, .Error, "not a directory", path, "put", source, "/ONE.TXT/X.TXT")
	expect_rejected(t, .Error, "is a directory", path, "get", "/DIR", scratch_path("x.bin"))
	expect_rejected(t, .Error, "path", path, "put", source, "ONE2.TXT")
	expect_rejected(t, .Error, "path", path, "ls", "/DIR/")
	expect_rejected(t, .Error, "host", path, "put", scratch_path("missing.bin"), "/NEW.TXT")
}

@(test)
a_full_disk_and_oversize_files_are_rejected :: proc(t: ^testing.T) {
	path := new_image("full.img")
	free_bytes := 16287 * 512
	too_big := host_file("big.bin", pattern(free_bytes + 1))
	expect_rejected(t, .Error, "space", path, "put", too_big, "/BIG.BIN")
	exact := host_file("exact.bin", pattern(free_bytes))
	expect_ok(t, path, "put", exact, "/EXACT.BIN")
	one := host_file("one.bin", pattern(1))
	expect_rejected(t, .Error, "space", path, "put", one, "/ONE.BIN")
	expect_rejected(t, .Error, "space", path, "mkdir", "/D")
	empty := host_file("empty.bin", pattern(0))
	expect_ok(t, path, "put", empty, "/EMPTY.BIN")
	target := scratch_path("exact.out")
	expect_ok(t, path, "get", "/EXACT.BIN", target)
	testing.expect(t, slice.equal(read_image(target), pattern(free_bytes)))
}

@(test)
a_subdirectory_grows_past_one_cluster :: proc(t: ^testing.T) {
	path := new_image("grow.img")
	expect_ok(t, path, "mkdir", "/D")
	empty := host_file("empty.bin", pattern(0))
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
a_full_root_directory_is_rejected :: proc(t: ^testing.T) {
	path := new_image("root.img")
	disk := Disk{data = read_image(path), version = VERSION_1}
	out: strings.Builder
	strings.builder_init(&out, context.temp_allocator)
	empty := host_file("empty.bin", pattern(0))
	for i in 0 ..< 512 {
		failure, message := execute(&disk, {"put", empty, fmt.tprintf("/R%d", i)}, Options{}, &out)
		testing.expectf(t, failure == .None, "entry %d: %s", i, message)
	}
	failure, message := execute(&disk, {"put", empty, "/OVER"}, Options{}, &out)
	testing.expect_value(t, failure, Failure.Error)
	testing.expect(t, strings.contains(message, "full"))
}

@(test)
bad_images_and_command_lines_are_refused :: proc(t: ^testing.T) {
	failure, _, _ := cli()
	testing.expect_value(t, failure, Failure.Usage)
	failure, _, _ = cli("x.img", "frobnicate")
	testing.expect_value(t, failure, Failure.Usage)
	path := new_image("usage.img")
	failure, _, _ = cli(path, "ls")
	testing.expect_value(t, failure, Failure.Usage)
	failure, _, _ = cli(path, "put", "a")
	testing.expect_value(t, failure, Failure.Usage)

	short := host_file("short.img", pattern(4096))
	expect_rejected(t, .Error, "8 MiB", short, "ls", "/")
	broken := slice.clone(read_image(path), context.temp_allocator)
	broken[0] = 0
	bad_magic := host_file("magic.img", broken)
	expect_rejected(t, .Error, "boot block", bad_magic, "ls", "/")
	missing := scratch_path("absent.img")
	os.remove(missing)
	failure, _, _ = cli(missing, "ls", "/")
	testing.expect_value(t, failure, Failure.Error)
}

@(test)
a_corrupt_chain_is_reported :: proc(t: ^testing.T) {
	path := new_image("corrupt.img")
	expect_ok(t, path, "put", host_file("in.bin", pattern(1500)), "/F.BIN")
	image := slice.clone(read_image(path), context.temp_allocator)
	// Point the chain of the file back at its first cluster.
	image[512 + 2 * 98] = 97
	image[512 + 2 * 98 + 1] = 0
	loop := host_file("loop.img", image)
	expect_rejected(t, .Error, "corrupt", loop, "get", "/F.BIN", scratch_path("x.bin"))
}

@(test)
non_ascii_names_are_rejected :: proc(t: ^testing.T) {
	path := new_image("ascii.img")
	source := host_file("in.bin", pattern(1))
	expect_rejected(t, .Error, "name", path, "put", source, "/\u017Fx.TXT")
	expect_rejected(t, .Error, "name", path, "mkdir", "/\u0131")
	expect_rejected(t, .Error, "name", path, "ls", "/\u00E9")
}

