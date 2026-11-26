package disk

import "core:fmt"
import "core:slice"
import "core:strings"
import "core:testing"

// build_v1_tree makes a v1 image with a deleted slot and a subdirectory that spans two clusters.
build_v1_tree :: proc(t: ^testing.T, path: string) {
	expect_ok(t, path, "mkdir", "/SYS")
	expect_ok(t, path, "put", host_file("a.bin", pattern(1500)), "/ZED.TXT")
	expect_ok(t, path, "mkdir", "/SYS/BIN")
	expect_ok(t, path, "put", host_file("b.bin", pattern(512)), "/SYS/BIN/TOOL.C32")
	expect_ok(t, path, "put", host_file("c.bin", pattern(0)), "/SYS/EMPTY")
	expect_ok(t, path, "put", host_file("d.bin", pattern(1)), "/SYS/ONE")
	expect_ok(t, path, "put", host_file("e.bin", pattern(40)), "/GONE")
	expect_ok(t, path, "rm", "/GONE")
	expect_ok(t, path, "mkdir", "/EMPTYDIR")
	for i in 0 ..< 30 {
		expect_ok(t, path, "put", host_file("f.bin", pattern(i * 3)), fmt.tprintf("/SYS/F%d", i))
	}
}

// build_v2_tree replays the entries of build_v1_tree in the depth-first walk order of the upgrade.
build_v2_tree :: proc(t: ^testing.T, path: string) {
	expect_ok(t, path, "mkdir", "/SYS")
	expect_ok(t, path, "mkdir", "/SYS/BIN")
	expect_ok(t, path, "put", host_file("b.bin", pattern(512)), "/SYS/BIN/TOOL.C32")
	expect_ok(t, path, "put", host_file("c.bin", pattern(0)), "/SYS/EMPTY")
	expect_ok(t, path, "put", host_file("d.bin", pattern(1)), "/SYS/ONE")
	for i in 0 ..< 30 {
		expect_ok(t, path, "put", host_file("f.bin", pattern(i * 3)), fmt.tprintf("/SYS/F%d", i))
	}
	expect_ok(t, path, "put", host_file("a.bin", pattern(1500)), "/ZED.TXT")
	expect_ok(t, path, "mkdir", "/EMPTYDIR")
}

@(test)
upgrade_keeps_content_and_stamps_in_walk_order :: proc(t: ^testing.T) {
	path := new_image("upgrade.img")
	build_v1_tree(t, path)
	expect_ok(t, path, "upgrade")
	testing.expect_value(t, read_image(path)[4], 2)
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
	upgraded := new_image("upeq1.img")
	build_v1_tree(t, upgraded)
	expect_ok(t, upgraded, "upgrade")
	replayed := new_v2_image("upeq2.img")
	build_v2_tree(t, replayed)
	testing.expect(t, slice.equal(read_image(upgraded), read_image(replayed)))
}

@(test)
upgrade_failures_leave_the_v1_image_untouched :: proc(t: ^testing.T) {
	path := new_image("upfail.img")
	empty := host_file("empty.bin", pattern(0))
	for i in 0 ..< 300 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/R%d", i))
	}
	expect_rejected(t, .Error, "full", path, "upgrade")
	testing.expect_value(t, read_image(path)[4], 1)
	// A corrupt chain is reported too.
	corrupt := patched_image(t, "upcorrupt.img", proc(image: []byte) {
		image[512 + 2 * 98] = 0xFF
		image[512 + 2 * 98 + 1] = 0xFF
	})
	expect_rejected(t, .Error, "corrupt", corrupt, "upgrade")
}
