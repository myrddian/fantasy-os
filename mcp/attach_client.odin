/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#+build darwin, linux
package mcp

import "core:bytes"
import "core:c"
import "core:sys/posix"
import "core:time"

forward_call :: proc(path: string, call: Reply, frame: []byte, long_run: bool) -> bool {
	address, length, error := socket_address(path)
	if error != "" {
		return tool_error(call, error)
	}
	fd := new_socket()
	if fd == INVALID_SOCKET {
		return tool_error(call, "Could not create a socket for the desktop connection")
	}
	defer posix.close(fd)
	start := time.tick_now()
	if !connect_desktop(fd, &address, length, start) {
		return tool_error(call, "CONS-32 desktop is unavailable. Open it with --listen for this socket")
	}
	if !send_request(fd, frame, start) {
		return tool_error(call, "Could not send the complete request to the CONS-32 desktop")
	}
	buffer: [MAX_RESPONSE_BYTES]byte
	timeout := GUEST_RUN_WALL if long_run else ATTACH_TIMEOUT
	response, ok := receive_response(fd, buffer[:], start, timeout)
	if !ok {
		return tool_error(call, "CONS-32 desktop did not reply. The request may have run")
	}
	if !response_matches(response, call.id) {
		return tool_error(call, "CONS-32 desktop returned an invalid reply. The request may have run")
	}
	return write_frame(call, response)
}

@(private)
connect_desktop :: proc(
	fd: posix.FD,
	address: ^posix.sockaddr_un,
	length: posix.socklen_t,
	start: time.Tick,
) -> bool {
	if posix.connect(fd, (^posix.sockaddr)(address), length) == .OK {
		return true
	}
	if posix.errno() != .EINPROGRESS || !socket_ready(fd, {.OUT}, start) {
		return false
	}
	code: c.int
	size := posix.socklen_t(size_of(code))
	return posix.getsockopt(fd, posix.SOL_SOCKET, .ERROR, &code, &size) == .OK && code == 0
}

@(private)
socket_ready :: proc(fd: posix.FD, events: posix.Poll_Event, start: time.Tick, timeout := ATTACH_TIMEOUT) -> bool {
	poll := posix.pollfd{fd = fd, events = events}
	for {
		left := timeout - time.tick_since(start)
		if left <= 0 {
			return false
		}
		ms := c.int(time.duration_milliseconds(left) + 1)
		count := posix.poll(&poll, 1, ms)
		if count >= 0 || posix.errno() != .EINTR {
			return count > 0 && (poll.revents & events != {} || .HUP in poll.revents)
		}
	}
}

@(private)
send_request :: proc(fd: posix.FD, frame: []byte, start: time.Tick) -> bool {
	request: [len(ATTACH_PREFIX) + MAX_FRAME_BYTES + 1]byte
	count := copy(request[:], ATTACH_PREFIX)
	count += copy(request[count:], frame)
	request[count] = '\n'
	data := request[:count + 1]
	for len(data) != 0 && socket_ready(fd, {.OUT}, start) {
		size := socket_send(fd, data)
		if size > 0 {
			data = data[size:]
		} else if size == 0 || !socket_would_wait() {
			return false
		}
	}
	return len(data) == 0
}

@(private)
receive_response :: proc(fd: posix.FD, buffer: []byte, start: time.Tick, timeout: time.Duration) -> ([]byte, bool) {
	count := 0
	for count < len(buffer) && socket_ready(fd, {.IN}, start, timeout) {
		data := buffer[count:]
		size := socket_recv(fd, data)
		if size > 0 {
			newline := bytes.index_byte(data[:size], '\n')
			if newline >= 0 {
				return buffer[:count + newline], count + newline > 0
			}
			count += size
		} else if size == 0 || !socket_would_wait() {
			break
		}
	}
	return nil, false
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
