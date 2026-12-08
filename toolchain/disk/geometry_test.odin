/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:strings"
import "core:testing"

// The tests take every offset from the geometry that format gives a new image, never a sector number.
v3 :: proc() -> Geometry {
	return geometry_for(FORMAT_SECTORS)
}

root_byte :: proc() -> int {
	return SECTOR_BYTES * v3().root_start
}

table_byte :: proc() -> int {
	return SECTOR_BYTES * v3().table_start
}

data_clusters :: proc() -> int {
	return v3().data_end - v3().data_start
}

@(test)
formatted_boot_block_is_the_formula :: proc(t: ^testing.T) {
	disk := new_disk(IMAGE_BYTES, VERSION_3, context.temp_allocator)
	format_image(disk)
	g, message := read_geometry(disk.data, FORMAT_SECTORS)
	testing.expect_value(t, message, "")
	testing.expect_value(t, g, v3())
	testing.expect(t, g.data_end - 1 <= LAST_CLUSTER)
	testing.expect_value(t, g.table_sectors * SECTOR_BYTES, 2 * g.sectors)
}

@(test)
a_short_total_is_refused :: proc(t: ^testing.T) {
	disk := new_disk(IMAGE_BYTES, VERSION_3, context.temp_allocator)
	format_image(disk)
	g := v3()
	g.sectors -= 1
	write_geometry(disk.data, g)
	_, message := read_geometry(disk.data, FORMAT_SECTORS)
	testing.expectf(t, strings.contains(message, "total sectors"), "message %q", message)
}

@(test)
a_root_inside_the_table_is_refused :: proc(t: ^testing.T) {
	disk := new_disk(IMAGE_BYTES, VERSION_3, context.temp_allocator)
	format_image(disk)
	g := v3()
	g.root_start -= 1
	write_geometry(disk.data, g)
	_, message := read_geometry(disk.data, FORMAT_SECTORS)
	testing.expectf(t, strings.contains(message, "root start"), "message %q", message)
}

@(test)
overlapping_regions_are_refused :: proc(t: ^testing.T) {
	cases := [?]struct {
		field: string,
		edit:  proc(g: ^Geometry),
	} {
		{"table start", proc(g: ^Geometry) {g.table_start = 0}},
		{"table sectors", proc(g: ^Geometry) {g.table_sectors -= 1}},
		{"root sectors", proc(g: ^Geometry) {g.root_sectors += 1}},
		{"data start", proc(g: ^Geometry) {g.data_start -= 1}},
		{"data start", proc(g: ^Geometry) {g.data_start = g.data_end}},
	}
	for test in cases {
		g := v3()
		test.edit(&g)
		message := check_geometry(g, FORMAT_SECTORS)
		testing.expectf(t, strings.contains(message, test.field), "%s: message %q", test.field, message)
	}
}

legacy_data_clusters :: proc() -> int {
	g := geometry_for(LEGACY_IMAGE_BYTES / SECTOR_BYTES)
	return g.data_end - g.data_start
}

first_data :: proc() -> int {
	return v3().data_start
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
