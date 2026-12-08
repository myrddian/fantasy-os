#+build !darwin
#+build !linux
package hostfile

import "core:os"

lock_directory :: proc(_: string) -> (^os.File, os.Error) {
	return nil, nil
}

resolve_existing :: proc(path: string, allocator := context.allocator) -> string {
	return path
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
