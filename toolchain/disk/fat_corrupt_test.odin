package disk

import "core:fmt"
import "core:slice"
import "core:testing"

patched_image :: proc(t: ^testing.T, name: string, patch: proc(image: []byte)) -> string {
	path := new_image(name)
	expect_ok(t, path, "put", host_file("in.bin", pattern(1500)), "/F.BIN")
	expect_ok(t, path, "put", host_file("empty.bin", pattern(0)), "/E.BIN")
	expect_ok(t, path, "mkdir", "/D")
	image := slice.clone(read_image(path), context.temp_allocator)
	patch(image)
	return host_file(fmt.tprintf("p-%s", name), image)
}

@(test)
inconsistent_chains_and_entries_are_corrupt :: proc(t: ^testing.T) {
	// Root entries in creation order: F.BIN, E.BIN, D. F.BIN holds clusters 97-99.
	longer := patched_image(t, "longer.img", proc(image: []byte) {
		image[512 + 2 * 99] = 120
		image[512 + 2 * 120] = 0xFF
		image[512 + 2 * 120 + 1] = 0xFF
	})
	expect_rejected(t, .Error, "corrupt", longer, "get", "/F.BIN", scratch_path("x.bin"))
	shorter := patched_image(t, "shorter.img", proc(image: []byte) {
		image[512 + 2 * 98] = 0xFF
		image[512 + 2 * 98 + 1] = 0xFF
	})
	expect_rejected(t, .Error, "corrupt", shorter, "get", "/F.BIN", scratch_path("x.bin"))
	empty_with_cluster := patched_image(t, "empty.img", proc(image: []byte) {
		image[512 * 65 + 32 + 26] = 97
	})
	expect_rejected(t, .Error, "corrupt", empty_with_cluster, "get", "/E.BIN", scratch_path("x.bin"))
	aliased := patched_image(t, "alias.img", proc(image: []byte) {
		image[512 * 65 + 64 + 26] = 0
		image[512 * 65 + 64 + 27] = 0
	})
	expect_rejected(t, .Error, "corrupt", aliased, "ls", "/D")
	expect_rejected(t, .Error, "corrupt", aliased, "rm", "/D")
}

@(test)
freeing_leaves_the_data_area_untouched :: proc(t: ^testing.T) {
	path := new_image("scrub.img")
	expect_ok(t, path, "put", host_file("in.bin", pattern(1500)), "/F.BIN")
	before := slice.clone(read_image(path)[512 * 97:512 * 100], context.temp_allocator)
	expect_ok(t, path, "rm", "/F.BIN")
	testing.expect(t, slice.equal(read_image(path)[512 * 97:512 * 100], before))
}
