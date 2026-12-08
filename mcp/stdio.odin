/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:fmt"
import "core:io"
import "core:os"
import "cons32:simulator/machine"

run_stdio :: proc(system: ^machine.Machine, attach: string) -> bool {
	server := Server{system = system, attach = attach, sink = {data = system, write = write_stdio}}
	if !read_stdio(&server) {
		fmt.eprintln("MCP stdio session ended with an I/O or serialization error")
		return false
	}
	return true
}

read_stdio :: proc(server: ^Server) -> bool {
	chunk: [4096]byte
	frame: [MAX_FRAME_BYTES]byte
	count := 0
	oversized := false

	for {
		size, err := os.read(os.stdin, chunk[:])
		for value in chunk[:size] {
			if value == '\n' {
				if !finish_frame(server, frame[:count], oversized) {
					return false
				}
				count, oversized = 0, false
			} else if count < len(frame) {
				frame[count] = value
				count += 1
			} else {
				oversized = true
			}
		}
		if err == io.Error.EOF || size == 0 && err == nil {
			if oversized || count > 0 {
				return finish_frame(server, nil, oversized)
			}
			return true
		}
		if err != nil {
			return false
		}
	}
}

// Writes one newline-terminated frame, or fails when it exceeds the response cap.
write_stdio :: proc(data_ptr: rawptr, data: []byte) -> bool {
	if data_ptr != nil {
		machine.checkpoint_disk((^machine.Machine)(data_ptr))
	}
	if len(data) + 1 > MAX_RESPONSE_BYTES {
		return false
	}
	_, write_err := os.write(os.stdout, data)
	if write_err != nil {
		return false
	}
	_, newline_err := os.write(os.stdout, []byte{'\n'})
	return newline_err == nil
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
