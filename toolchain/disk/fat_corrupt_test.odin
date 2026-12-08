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

patched_image :: proc(t: ^testing.T, name: string, patch: proc(image: []byte)) -> string {
	path := new_image(t, name)
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(1500)), "/F.BIN")
	expect_ok(t, path, "put", host_file(t, "empty.bin", pattern(0)), "/E.BIN")
	expect_ok(t, path, "mkdir", "/D")
	image := slice.clone(read_image(path), context.temp_allocator)
	patch(image)
	return host_file(t, fmt.tprintf("p-%s", name), image)
}

@(test)
inconsistent_chains_and_entries_are_corrupt :: proc(t: ^testing.T) {
	// Root entries in creation order: F.BIN, E.BIN, D. F.BIN holds the first three data clusters.
	longer := patched_image(t, "longer.img", proc(image: []byte) {
		set_table(image, first_data() + 2, u16(first_data() + 23))
		set_table(image, first_data() + 23, CHAIN_END)
	})
	expect_rejected(t, .Error, "corrupt", longer, "get", "/F.BIN", scratch_path(t, "x.bin"))
	shorter := patched_image(t, "shorter.img", proc(image: []byte) {
		set_table(image, first_data() + 1, CHAIN_END)
	})
	expect_rejected(t, .Error, "corrupt", shorter, "get", "/F.BIN", scratch_path(t, "x.bin"))
	empty_with_cluster := patched_image(t, "empty.img", proc(image: []byte) {
		endian.put_u32(image[root_byte() + 64 + 48:][:4], .Little, u32(v3().data_start))
	})
	expect_rejected(t, .Error, "corrupt", empty_with_cluster, "get", "/E.BIN", scratch_path(t, "x.bin"))
	aliased := patched_image(t, "alias.img", proc(image: []byte) {
		endian.put_u32(image[root_byte() + 128 + 48:][:4], .Little, 0)
	})
	expect_rejected(t, .Error, "corrupt", aliased, "ls", "/D")
	expect_rejected(t, .Error, "corrupt", aliased, "rm", "/D")
}

@(test)
freeing_leaves_the_data_area_untouched :: proc(t: ^testing.T) {
	path := new_image(t, "scrub.img")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(1500)), "/F.BIN")
	before := slice.clone(read_image(path)[512 * first_data():512 * (first_data() + 3)], context.temp_allocator)
	expect_ok(t, path, "rm", "/F.BIN")
	testing.expect(t, slice.equal(read_image(path)[512 * first_data():512 * (first_data() + 3)], before))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
