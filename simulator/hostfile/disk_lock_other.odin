/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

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
