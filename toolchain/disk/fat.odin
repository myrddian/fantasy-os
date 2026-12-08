/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:encoding/endian"
import "core:fmt"

FREE :: 0x0000
RESERVED :: 0xFFFE
CHAIN_END :: 0xFFFF

table_get :: proc(disk: Disk, cluster: int) -> u16 {
	value, _ := endian.get_u16(disk.data[SECTOR_BYTES * disk.geometry.table_start + 2 * cluster:][:2], .Little)
	return value
}

table_set :: proc(disk: Disk, cluster: int, value: u16) {
	endian.put_u16(disk.data[SECTOR_BYTES * disk.geometry.table_start + 2 * cluster:][:2], .Little, value)
}

sector :: proc(disk: Disk, number: int) -> []byte {
	return disk.data[SECTOR_BYTES * number:][:SECTOR_BYTES]
}

// chain_of lists the clusters of a chain from its first cluster. The result uses the temporary allocator.
chain_of :: proc(disk: Disk, first: int) -> (chain: [dynamic]int, message: string) {
	chain = make([dynamic]int, context.temp_allocator)
	start, end := data_start(disk), data_end(disk)
	cluster := first
	for {
		if cluster < start || cluster >= end || len(chain) == end - start {
			return nil, fmt.tprintf("corrupt cluster chain at cluster %d", cluster)
		}
		append(&chain, cluster)
		next := int(table_get(disk, cluster))
		if next == CHAIN_END {
			return chain, ""
		}
		cluster = next
	}
}

free_cluster_count :: proc(disk: Disk) -> int {
	count := 0
	for cluster in data_start(disk) ..< data_end(disk) {
		if table_get(disk, cluster) == FREE {
			count += 1
		}
	}
	return count
}

// allocate_chain takes the count lowest free clusters in ascending order and links them. It
// changes nothing when too few are free.
allocate_chain :: proc(disk: Disk, count: int) -> (chain: [dynamic]int, ok: bool) {
	chain = make([dynamic]int, context.temp_allocator)
	for cluster in data_start(disk) ..< data_end(disk) {
		if len(chain) == count {
			break
		}
		if table_get(disk, cluster) == FREE {
			append(&chain, cluster)
		}
	}
	if len(chain) != count {
		return nil, false
	}
	for cluster, index in chain {
		next := u16(chain[index + 1]) if index + 1 < count else CHAIN_END
		table_set(disk, cluster, next)
	}
	return chain, true
}

free_chain :: proc(disk: Disk, chain: [dynamic]int) {
	for cluster in chain {
		table_set(disk, cluster, FREE)
	}
}

// write_chain stores the data in the chain, zero padding the last cluster.
write_chain :: proc(disk: Disk, chain: [dynamic]int, data: []byte) {
	for cluster, index in chain {
		target := sector(disk, cluster)
		for &value in target {
			value = 0
		}
		copy(target, data[SECTOR_BYTES * index:])
	}
}

// read_chain returns size bytes from the chain starting at first. The result uses the temporary allocator.
read_chain :: proc(disk: Disk, first, size: int) -> (data: []byte, message: string) {
	if size == 0 {
		if first != 0 {
			return nil, "corrupt file: an empty file has a first cluster"
		}
		return nil, ""
	}
	chain, chain_message := chain_of(disk, first)
	if chain_message != "" {
		return nil, chain_message
	}
	if len(chain) != (size + SECTOR_BYTES - 1) / SECTOR_BYTES {
		return nil, "corrupt cluster chain: its length does not match the file size"
	}
	data = make([]byte, size, context.temp_allocator)
	for cluster, index in chain {
		start := SECTOR_BYTES * index
		if start < size {
			copy(data[start:], sector(disk, cluster))
		}
	}
	return data, ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
