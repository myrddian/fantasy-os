/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#+build darwin, linux
package mcp

import "core:c"
import "core:strings"
import "core:sys/posix"
import "core:time"

ATTACH_PREFIX :: "CONS32-ATTACH-1 "
ATTACH_TIMEOUT :: 3 * time.Second
INVALID_SOCKET :: posix.FD(-1)

// A socket pathname is usable only inside a directory private to this user.
socket_address :: proc(path: string) -> (address: posix.sockaddr_un, length: posix.socklen_t, error: string) {
	length = 0
	if len(path) == 0 || path[0] != '/' || len(path) >= len(address.sun_path) ||
	   strings.index_byte(path, 0) >= 0 {
		return address, length, "Use a short absolute path for the attach socket"
	}
	separator := strings.last_index_byte(path, '/')
	if separator <= 0 || separator == len(path) - 1 {
		return address, length, "The attach socket needs a pathname inside a private directory"
	}
	parent: [len(address.sun_path)]byte
	copy(parent[:], path[:separator])
	info: posix.stat_t
	if posix.stat(cstring(&parent[0]), &info) != .OK || !posix.S_ISDIR(info.st_mode) ||
	   info.st_uid != posix.geteuid() || info.st_mode & (posix.S_IRWXG | posix.S_IRWXO) != {} {
		return address, length, "Create a private attach directory owned by you with mode 0700"
	}
	address.sun_family = posix.sa_family_t(posix.AF.UNIX)
	copy(address.sun_path[:], transmute([]c.char)path)
	length = posix.socklen_t(int(offset_of(posix.sockaddr_un, sun_path)) + len(path) + 1)
	when ODIN_OS == .Darwin {
		address.sun_len = c.uchar(length)
	}
	return address, length, ""
}

configure_socket :: proc(fd: posix.FD) -> bool {
	flags := posix.fcntl(fd, .GETFL)
	return flags >= 0 && posix.fcntl(fd, .SETFL, flags | posix.O_NONBLOCK) == 0 &&
	       posix.fcntl(fd, .SETFD, posix.FD_CLOEXEC) == 0
}

new_socket :: proc() -> posix.FD {
	fd := posix.socket(.UNIX, .STREAM)
	if fd != INVALID_SOCKET && !configure_socket(fd) {
		posix.close(fd)
		return INVALID_SOCKET
	}
	return fd
}

socket_send :: proc(fd: posix.FD, data: []byte) -> int {
	return int(posix.send(fd, raw_data(data), c.size_t(len(data)), {.NOSIGNAL}))
}

socket_recv :: proc(fd: posix.FD, data: []byte) -> int {
	return int(posix.recv(fd, raw_data(data), c.size_t(len(data)), {}))
}

socket_would_wait :: proc() -> bool {
	error := posix.errno()
	return error == .EAGAIN || error == .EWOULDBLOCK || error == .EINTR
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
