/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#+build !darwin
#+build !linux
package mcp

import "core:fmt"
import "cons32:simulator/debugview"

Attach_Listener :: struct {}
ATTACH_UNAVAILABLE :: "Desktop attach is supported on macOS and Linux"

attach_listen :: proc(_: ^Attach_Listener, _: string) -> bool {
	fmt.eprintln(ATTACH_UNAVAILABLE)
	return false
}

attach_close :: proc(_: ^Attach_Listener) {}
attach_service :: proc(_: ^Attach_Listener, _: ^debugview.Debug_View) {}

forward_call :: proc(_: string, call: Reply, _: []byte, _: bool) -> bool {
	return tool_error(call, ATTACH_UNAVAILABLE)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
