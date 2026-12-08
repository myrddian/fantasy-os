/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"
import "core:fmt"

// The geometry of a FAT image is data: the boot block's words at offsets 8-28 (ADR 0023, amendment).
// Only format and upgrade choose one, by geometry_for. Every other reader takes the boot block's and
// checks it against the medium with read_geometry.
ROOT_SECTORS :: 32
LAST_CLUSTER :: 0xFFFD // FFFE and FFFF are table values
GEOMETRY_OFFSET :: 8

// Geometry is a format's sector map. The data clusters are data_start up to, not including, data_end.
Geometry :: struct {
	sectors:       int,
	table_start:   int,
	table_sectors: int,
	root_start:    int,
	root_sectors:  int,
	data_start:    int,
	data_end:      int,
}

// geometry_for is the format formula: a table of one 16-bit entry per sector from sector 1, the
// root's 32 sectors after it and the data clusters after that, to the smaller of total - 1 and FFFD.
geometry_for :: proc(sectors: int) -> Geometry {
	table := table_sectors_for(sectors)
	return {
		sectors = sectors,
		table_start = 1,
		table_sectors = table,
		root_start = 1 + table,
		root_sectors = ROOT_SECTORS,
		data_start = 1 + table + ROOT_SECTORS,
		data_end = data_end_for(sectors),
	}
}

table_sectors_for :: proc(sectors: int) -> int {
	return (2 * sectors + SECTOR_BYTES - 1) / SECTOR_BYTES
}

data_end_for :: proc(sectors: int) -> int {
	return min(sectors - 1, LAST_CLUSTER) + 1
}

// geometry_words are the boot block's words at offsets 8, 12, 16, 20, 24 and 28.
geometry_words :: proc(g: Geometry) -> [6]int {
	return {g.sectors, g.table_start, g.table_sectors, g.root_start, g.root_sectors, g.data_start}
}

write_geometry :: proc(data: []byte, g: Geometry) {
	for word, index in geometry_words(g) {
		endian.put_u32(data[GEOMETRY_OFFSET + 4 * index:][:4], .Little, u32(word))
	}
}

// read_geometry takes the geometry from a boot block and checks it against a medium of the given
// number of sectors, with the same checks, in the same order, as the kernel and fsck. A failed
// check names the field.
read_geometry :: proc(data: []byte, medium: int) -> (g: Geometry, message: string) {
	words: [6]int
	for &word, index in words {
		value, _ := endian.get_u32(data[GEOMETRY_OFFSET + 4 * index:][:4], .Little)
		word = int(value)
	}
	g = Geometry{
		sectors = words[0],
		table_start = words[1],
		table_sectors = words[2],
		root_start = words[3],
		root_sectors = words[4],
		data_start = words[5],
		data_end = data_end_for(words[0]),
	}
	return g, check_geometry(g, medium)
}

check_geometry :: proc(g: Geometry, medium: int) -> string {
	table_end := g.table_start + g.table_sectors
	root_end := g.root_start + g.root_sectors
	switch {
	case g.sectors != medium:
		return fmt.tprintf("total sectors is %d, but the medium has %d", g.sectors, medium)
	case g.table_start != 1:
		return fmt.tprintf("table start is %d, but it must be 1", g.table_start)
	case g.table_sectors < table_sectors_for(g.sectors):
		return fmt.tprintf("table sectors is %d, too few for %d entries", g.table_sectors, g.sectors)
	case g.table_sectors >= g.sectors:
		return fmt.tprintf("table sectors is %d, as many as the disk has", g.table_sectors)
	case g.root_start < table_end || g.root_start >= g.sectors:
		return fmt.tprintf("root start is %d, outside sectors %d-%d", g.root_start, table_end, g.sectors - 1)
	case g.root_sectors != ROOT_SECTORS:
		return fmt.tprintf("root sectors is %d, but it must be %d", g.root_sectors, ROOT_SECTORS)
	case g.data_start < root_end:
		return fmt.tprintf("data start is %d, inside the root, which ends before %d", g.data_start, root_end)
	case g.data_start >= g.data_end:
		return fmt.tprintf("data start is %d, but the last cluster is %d", g.data_start, g.data_end - 1)
	}
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
