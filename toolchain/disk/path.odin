/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"
import "core:strings"

// parse_path turns an absolute path into names. The components . and .. are resolved here, and
// .. at the root stays at the root. The result uses the temporary allocator.
parse_path :: proc(version: int, path: string) -> (names: [dynamic]Name, message: string) {
	if !strings.has_prefix(path, "/") {
		return nil, fmt.tprintf("invalid path %q: it must start with /", path)
	}
	names = make([dynamic]Name, context.temp_allocator)
	if path == "/" {
		return names, ""
	}
	for part in strings.split(path[1:], "/", context.temp_allocator) {
		switch part {
		case "":
			return nil, fmt.tprintf("invalid path %q: empty component", path)
		case ".":
		case "..":
			if len(names) > 0 {
				pop(&names)
			}
		case:
			name, ok := parse_name(version, part)
			if !ok {
				return nil, fmt.tprintf("invalid name %q: %s", part, name_rule(version))
			}
			append(&names, name)
		}
	}
	return names, ""
}

// creatable_name checks that the last component of a path can name a new entry.
creatable_name :: proc(path: string) -> string {
	last := path[strings.last_index_byte(path, '/') + 1:]
	if last == "" || last == "." || last == ".." {
		return fmt.tprintf("invalid name %q", path)
	}
	return ""
}

// open_directory walks names from the root. Each one must be a subdirectory.
open_directory :: proc(disk: Disk, names: []Name) -> (dir: Directory, message: string) {
	for name in names {
		slot, found, find_message := find_entry(disk, dir, name)
		if find_message != "" {
			return 0, find_message
		}
		if !found {
			return 0, fmt.tprintf("%s: not found", name_string(name))
		}
		entry := decode_entry(disk, slot)
		if !entry.is_dir {
			return 0, fmt.tprintf("%s: not a directory", format_name(entry))
		}
		if entry.cluster < data_start(disk) {
			return 0, fmt.tprintf("%s: corrupt directory entry with first cluster %d", format_name(entry), entry.cluster)
		}
		dir = Directory(entry.cluster)
	}
	return dir, ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
