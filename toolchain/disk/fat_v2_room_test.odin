/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"
import "core:slice"
import "core:testing"

@(test)
an_exhausted_counter_fails_every_stamping_command :: proc(t: ^testing.T) {
	path := new_image(t, "v2exhaust.img")
	expect_ok(t, path, "put", host_file(t, "in.bin", pattern(700)), "/F")
	image := slice.clone(read_image(path), context.temp_allocator)
	image[32], image[33], image[34], image[35] = 0xFF, 0xFF, 0xFF, 0xFF
	patched := host_file(t, "v2exhaust2.img", image)
	source := host_file(t, "one.bin", pattern(10))
	expect_rejected(t, .Error, "exhausted", patched, "put", source, "/NEW")
	expect_rejected(t, .Error, "exhausted", patched, "mkdir", "/NEWDIR")
	expect_rejected(t, .Error, "exhausted", patched, "write", source, "/F")
	expect_rejected(t, .Error, "exhausted", patched, "write", source, "/NEW")
	expect_rejected(t, .Error, "exhausted", patched, "append", source, "/F")
	// Commands that take no stamp still work.
	expect_ok(t, patched, "ls", "-l", "/")
	expect_ok(t, patched, "rm", "/F")
}

@(test)
a_create_into_a_full_root_fails_before_writing_data :: proc(t: ^testing.T) {
	path := new_image(t, "v2fullroot.img")
	empty := host_file(t, "empty.bin", pattern(0))
	for i in 0 ..< 256 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/R%d", i))
	}
	data := host_file(t, "data.bin", pattern(3000))
	expect_rejected(t, .Error, "full", path, "put", data, "/OVER")
	expect_rejected(t, .Error, "full", path, "write", data, "/OVER")
	expect_rejected(t, .Error, "full", path, "append", data, "/OVER")
	expect_rejected(t, .Error, "full", path, "mkdir", "/OVER")
}

@(test)
a_create_that_must_grow_a_directory_needs_one_more_cluster :: proc(t: ^testing.T) {
	path := new_image(t, "v2fullsub.img")
	empty := host_file(t, "empty.bin", pattern(0))
	expect_ok(t, path, "mkdir", "/D")
	for i in 0 ..< 6 {
		expect_ok(t, path, "put", empty, fmt.tprintf("/D/E%d", i))
	}
	// One cluster stays free: enough for the data of a put, not for the data and the growth.
	fill := host_file(t, "fill.bin", pattern((data_clusters() - 2) * SECTOR_BYTES))
	expect_ok(t, path, "put", fill, "/FILL")
	one_cluster := host_file(t, "one.bin", pattern(512))
	expect_rejected(t, .Error, "space", path, "put", one_cluster, "/D/X")
	expect_rejected(t, .Error, "space", path, "write", one_cluster, "/D/X")
	expect_rejected(t, .Error, "space", path, "mkdir", "/D/X")
	// Without data the entry alone needs only the growth cluster.
	expect_ok(t, path, "put", empty, "/D/X")
	testing.expect_value(t, counter_of(path), 9)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
