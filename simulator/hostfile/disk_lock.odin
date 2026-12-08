/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#+build darwin, linux
package hostfile

import "core:c"
import "core:os"
import "core:strings"
import "core:sys/posix"

@(private)
LOCK_EX :: 2

foreign import libc "system:c"

foreign libc {
	flock :: proc(fd, operation: c.int) -> c.int ---
}

// Lock the directory for a compare-and-replace without a lock file. The image inode
// changes on each checkpoint, so a lock on that inode would not cover the replacement.
lock_directory :: proc(path: string) -> (^os.File, os.Error) {
	parent := os.dir(path)
	dir, err := os.open("." if parent == "" else parent)
	if err != nil {
		return nil, err
	}
	if flock(c.int(os.fd(dir)), LOCK_EX) != 0 {
		err = os.Error(posix.errno())
		os.close(dir)
		return nil, err
	}
	return dir, nil
}

resolve_existing :: proc(path: string, allocator := context.allocator) -> string {
	input := strings.clone_to_cstring(path, context.temp_allocator)
	output: [4096]byte
	if posix.realpath(input, &output[0]) == nil {
		return path
	}
	return strings.clone(string(cstring(&output[0])), allocator)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
