package disk

import "core:encoding/endian"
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
	// Root entries in creation order: F.BIN, E.BIN, D. F.BIN holds clusters 289-291.
	longer := patched_image(t, "longer.img", proc(image: []byte) {
		set_table(image, 291, 312)
		set_table(image, 312, CHAIN_END)
	})
	expect_rejected(t, .Error, "corrupt", longer, "get", "/F.BIN", scratch_path("x.bin"))
	shorter := patched_image(t, "shorter.img", proc(image: []byte) {
		set_table(image, 290, CHAIN_END)
	})
	expect_rejected(t, .Error, "corrupt", shorter, "get", "/F.BIN", scratch_path("x.bin"))
	empty_with_cluster := patched_image(t, "empty.img", proc(image: []byte) {
		endian.put_u32(image[V2_ROOT + 64 + 48:][:4], .Little, DATA_START)
	})
	expect_rejected(t, .Error, "corrupt", empty_with_cluster, "get", "/E.BIN", scratch_path("x.bin"))
	aliased := patched_image(t, "alias.img", proc(image: []byte) {
		endian.put_u32(image[V2_ROOT + 128 + 48:][:4], .Little, 0)
	})
	expect_rejected(t, .Error, "corrupt", aliased, "ls", "/D")
	expect_rejected(t, .Error, "corrupt", aliased, "rm", "/D")
}

@(test)
freeing_leaves_the_data_area_untouched :: proc(t: ^testing.T) {
	path := new_image("scrub.img")
	expect_ok(t, path, "put", host_file("in.bin", pattern(1500)), "/F.BIN")
	before := slice.clone(read_image(path)[512 * 289:512 * 292], context.temp_allocator)
	expect_ok(t, path, "rm", "/F.BIN")
	testing.expect(t, slice.equal(read_image(path)[512 * 289:512 * 292], before))
}
