/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#+build darwin, linux
package mcp

import "core:bytes"
import "core:fmt"
import "core:sys/posix"
import "core:time"
import "cons32:simulator/debugview"

Attach_Listener :: struct {
	fd, peer: posix.FD,
	address: posix.sockaddr_un,
	created: posix.stat_t,
	accepted: time.Tick,
	fs_pending: Pending_FS,
	request: [len(ATTACH_PREFIX) + MAX_FRAME_BYTES + 1]byte,
	response: [MAX_RESPONSE_BYTES]byte,
	received, sent, response_size: int,
}

attach_listen :: proc(listener: ^Attach_Listener, path: string) -> bool {
	address, length, error := socket_address(path)
	if error != "" {
		fmt.eprintfln("%s: %s", path, error)
		return false
	}
	fd := new_socket()
	if fd == INVALID_SOCKET {
		fmt.eprintln("Could not open the desktop attach socket")
		return false
	}
	if posix.bind(fd, (^posix.sockaddr)(&address), length) != .OK {
		fmt.eprintfln("Could not bind desktop attach socket %s: %v", path, posix.errno())
		posix.close(fd)
		return false
	}
	listener^ = {fd = fd, peer = INVALID_SOCKET, address = address}
	socket_path := cstring(&listener.address.sun_path[0])
	if posix.lstat(socket_path, &listener.created) != .OK || posix.listen(fd, 4) != .OK {
		fmt.eprintfln("Could not listen on desktop attach socket %s: %v", path, posix.errno())
		attach_close(listener)
		return false
	}
	return true
}

attach_close :: proc(listener: ^Attach_Listener) {
	close_peer(listener)
	posix.close(listener.fd)
	path := cstring(&listener.address.sun_path[0])
	current: posix.stat_t
	if posix.lstat(path, &current) == .OK && posix.S_ISSOCK(current.st_mode) &&
	   current.st_dev == listener.created.st_dev && current.st_ino == listener.created.st_ino {
		posix.unlink(path)
	}
}

// Service at most one request per desktop frame. Keep short reads and writes across frames.
attach_service :: proc(listener: ^Attach_Listener, view: ^debugview.Debug_View) {
	if listener.peer == INVALID_SOCKET && !accept_peer(listener) {
		return
	}
	timeout := GUEST_RUN_WALL if listener.fs_pending.operation == .Run else ATTACH_TIMEOUT
	if time.tick_since(listener.accepted) >= timeout {
		close_peer(listener)
		return
	}
	if listener.response_size == 0 {
		if listener.fs_pending.address != 0 {
			if !fs_poll(&listener.fs_pending, view.paused) {
				close_peer(listener)
			}
		} else {
			read_request(listener, view)
		}
	}
	if listener.response_size != 0 {
		write_response(listener)
	}
}

@(private)
accept_peer :: proc(listener: ^Attach_Listener) -> bool {
	fd := posix.accept(listener.fd, nil, nil)
	if fd == INVALID_SOCKET {
		return false
	}
	if !configure_socket(fd) {
		posix.close(fd)
		return false
	}
	listener.peer = fd
	listener.accepted = time.tick_now()
	return true
}

@(private)
read_request :: proc(listener: ^Attach_Listener, view: ^debugview.Debug_View) {
	buffer := listener.request[listener.received:]
	size := socket_recv(listener.peer, buffer)
	if size <= 0 {
		if size == 0 || !socket_would_wait() {
			close_peer(listener)
		}
		return
	}
	newline := bytes.index_byte(buffer[:size], '\n')
	listener.received += size
	if newline < 0 {
		if listener.received == len(listener.request) {
			close_peer(listener)
		}
		return
	}
	frame := listener.request[:listener.received - size + newline]
	if len(frame) < len(ATTACH_PREFIX) || string(frame[:len(ATTACH_PREFIX)]) != ATTACH_PREFIX {
		close_peer(listener)
		return
	}
	server := Server{
		system = view.machine, view = view, fs_pending = &listener.fs_pending, lifecycle = .Ready,
		sink = {listener, capture_response},
	}
	if !finish_frame(&server, frame[len(ATTACH_PREFIX):], false) ||
	   listener.response_size == 0 && listener.fs_pending.address == 0 {
		close_peer(listener)
	}
}

@(private)
capture_response :: proc(data: rawptr, frame: []byte) -> bool {
	listener := (^Attach_Listener)(data)
	copy(listener.response[:], frame)
	listener.response[len(frame)] = '\n'
	listener.response_size = len(frame) + 1
	return true
}

@(private)
write_response :: proc(listener: ^Attach_Listener) {
	remaining := listener.response[listener.sent:listener.response_size]
	size := socket_send(listener.peer, remaining)
	if size > 0 {
		listener.sent += size
	}
	if size == len(remaining) || size == 0 || size < 0 && !socket_would_wait() {
		close_peer(listener)
	}
}

@(private)
close_peer :: proc(listener: ^Attach_Listener) {
	listener.fs_pending = {}
	if listener.peer != INVALID_SOCKET {
		posix.close(listener.peer)
	}
	listener.peer = INVALID_SOCKET
	listener.received, listener.sent, listener.response_size = 0, 0, 0
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
