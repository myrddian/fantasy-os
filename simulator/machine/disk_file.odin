/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:simulator/hostfile"

// The host-file side of the disk medium, shared by the monitor, MCP and desktop front ends.
// Each routine prints its own error and returns false.

// Reads a file into data and returns the byte count. Callers pass one extra byte so that growth
// or trailing bytes are rejected.
read_host_file :: proc(path: string, data: []byte) -> (int, bool) {
	file, open_error := os.open(path)
	if open_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(open_error))
		return 0, false
	}
	defer os.close(file)

	count, read_error := os.read_full(file, data)
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return 0, false
	}
	return count, true
}

// Loads an image of exactly DISK_BYTES, the way the monitor's --disk does. The medium is loaded
// before a program so that the clock is still zero.
load_disk_file :: proc(system: ^Machine, path: string) -> bool {
	data, err := make([]byte, DISK_BYTES + 1)
	if err != nil {
		fmt.eprintln("Could not allocate a disk image buffer")
		return false
	}
	defer delete(data)
	count, ok := read_host_file(path, data)
	if !ok {
		return false
	}
	if count != DISK_BYTES {
		fmt.eprintln(disk_size_message(path, count))
		return false
	}
	if !load_disk(system, data[:count]) {
		fmt.eprintfln("%s: a disk image loads only before the machine runs", path)
		return false
	}
	return true
}

// The refusal of an image of size bytes, naming its size and the medium's. The reader stops one
// byte past DISK_BYTES, so a larger size is reported as more than DISK_BYTES. The message is
// allocated with context.temp_allocator.
disk_size_message :: proc(path: string, size: int) -> string {
	actual := fmt.tprintf("%s%d", size > DISK_BYTES ? "more than " : "", min(size, DISK_BYTES))
	return fmt.tprintf(
		"%s: the disk image is %s bytes, but it must be %d bytes (32 MiB)",
		path,
		actual,
		DISK_BYTES,
	)
}

// Writes the whole medium to a host file.
save_disk_file :: proc(system: ^Machine, path: string) -> bool {
	image, err := make([]byte, DISK_BYTES)
	if err != nil {
		fmt.eprintln("Could not allocate a disk export buffer")
		return false
	}
	defer delete(image)
	if !copy_disk(system, image) {
		return false
	}
	write_error := hostfile.write_replace(path, image)
	if write_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(write_error))
		return false
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
