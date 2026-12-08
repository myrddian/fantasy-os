/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

WORKSPACE_PATH_BYTES :: 256
WORKSPACE_READ_BYTES :: 2048
WORKSPACE_UPLOAD_BYTES :: 262144
WORKSPACE_ENTRY_BYTES :: 52

WORKSPACE_MAGIC :: 0x31575343
WORKSPACE_INFO_WORD :: 15
FS_ACTIVE_INFO_WORD :: 16
WORKSPACE_VERSION_INFO_WORD :: 17
WORKSPACE_HEADER_BYTES :: 40
WORKSPACE_DATA_OFFSET :: WORKSPACE_HEADER_BYTES + WORKSPACE_PATH_BYTES
WORKSPACE_UPLOAD_OFFSET :: WORKSPACE_DATA_OFFSET + WORKSPACE_READ_BYTES
WORKSPACE_LOG_OFFSET :: WORKSPACE_UPLOAD_OFFSET + WORKSPACE_UPLOAD_BYTES
WORKSPACE_LOG_END :: WORKSPACE_LOG_OFFSET + WORKSPACE_PATH_BYTES + 20

Workspace_State :: enum u32 { Idle, Requested, Running, Done }
Workspace_Operation :: enum u32 { List = 1, Read, Write, Stat, Mkdir, Run }

Workspace_Upload :: struct {
	active: bool,
	id, address, version, count: u32,
	path: [WORKSPACE_PATH_BYTES]byte,
}

Workspace_Request :: struct {
	operation: Workspace_Operation,
	offset, count, version: u32,
	check_version: bool,
	path: string,
}

Workspace_Reply :: struct {
	result: i32,
	version, size: u32,
	data: []byte,
}

Workspace_Log :: struct {
	path: string,
	result: i32,
	version, length: u32,
	truncated: bool,
}

@(private)
kernel_info_extension :: proc(system: ^Machine, index: u32) -> u32 {
	magic, _ := peek_ram_word(system, KERNEL_INFO_ADDRESS)
	version, _ := peek_ram_word(system, KERNEL_INFO_ADDRESS + 4)
	if magic != KERNEL_MAGIC || version != KERNEL_VERSION {
		return 0
	}
	value, _ := peek_ram_word(system, KERNEL_INFO_ADDRESS + 4 * index)
	return value
}

@(private)
kernel_fs_busy :: proc(system: ^Machine) -> bool {
	return kernel_info_extension(system, FS_ACTIVE_INFO_WORD) == 1
}

workspace_address :: proc(system: ^Machine) -> u32 {
	address := kernel_info_extension(system, WORKSPACE_INFO_WORD)
	total := WORKSPACE_UPLOAD_OFFSET + WORKSPACE_UPLOAD_BYTES
	if address < POOL_START_ADDRESS || address % 4 != 0 ||
	   u64(address) + u64(total) > u64(system.ram_bytes) {
		return 0
	}
	magic, _ := peek_ram_word(system, address)
	return address if magic == WORKSPACE_MAGIC else 0
}

workspace_version :: proc(system: ^Machine) -> u32 {
	if workspace_address(system) == 0 {
		return 0
	}
	return max(1, kernel_info_extension(system, WORKSPACE_VERSION_INFO_WORD))
}

@(private)
POOL_START_ADDRESS :: 0x4000

workspace_state :: proc(system: ^Machine, address: u32) -> Workspace_State {
	state, _ := peek_ram_word(system, address + 4)
	return Workspace_State(state)
}

@(private)
workspace_word :: proc(system: ^Machine, address, value: u32) {
	endian.put_u32(system.ram[address:address + 4], .Little, value)
}

workspace_request :: proc(system: ^Machine, address: u32, request: Workspace_Request) {
	workspace_word(system, address + 8, u32(request.operation))
	workspace_word(system, address + 12, request.offset)
	workspace_word(system, address + 16, request.count)
	workspace_word(system, address + 20, request.version)
	workspace_word(system, address + 24, u32(request.check_version))
	path := address + WORKSPACE_HEADER_BYTES
	copy(system.ram[path:][:len(request.path)], request.path)
	system.ram[path + u32(len(request.path))] = 0
	workspace_word(system, address + 4, u32(Workspace_State.Requested))
	cpu.cons32_cpu_snoop_ram_write(system.cpu_state, address + 4, WORKSPACE_DATA_OFFSET - 4)
}

@(private)
workspace_acknowledge :: proc(system: ^Machine, address: u32) {
	workspace_word(system, address + 4, u32(Workspace_State.Idle))
	cpu.cons32_cpu_snoop_ram_write(system.cpu_state, address + 4, 4)
}

// The returned data aliases guest RAM until the machine runs again.
workspace_reply :: proc(system: ^Machine, address: u32) -> (Workspace_Reply, bool) {
	version, _ := peek_ram_word(system, address + 20)
	result, _ := peek_ram_word(system, address + 28)
	size, _ := peek_ram_word(system, address + 32)
	length, _ := peek_ram_word(system, address + 36)
	if length > WORKSPACE_READ_BYTES {
		return {}, false
	}
	workspace_acknowledge(system, address)
	start := address + WORKSPACE_DATA_OFFSET
	return {i32(result), version, size, system.ram[start:start + length]}, true
}

workspace_stage :: proc(system: ^Machine, address, offset: u32, data: []byte) {
	start := address + WORKSPACE_UPLOAD_OFFSET + offset
	copy(system.ram[start:][:len(data)], data)
	if len(data) != 0 {
		cpu.cons32_cpu_snoop_ram_write(system.cpu_state, start, u32(len(data)))
	}
}

workspace_stage_run :: proc(system: ^Machine, address: u32, cwd: string, arguments: []byte) {
	start := address + WORKSPACE_DATA_OFFSET
	copy(system.ram[start:][:len(cwd)], cwd)
	system.ram[start + u32(len(cwd))] = 0
	copy(system.ram[start + WORKSPACE_PATH_BYTES:][:len(arguments)], arguments)
	cpu.cons32_cpu_snoop_ram_write(system.cpu_state, start, WORKSPACE_PATH_BYTES + u32(len(arguments)))
}

workspace_has_log :: proc(system: ^Machine, address: u32) -> bool {
	return workspace_version(system) >= 4 && u64(address) + WORKSPACE_LOG_END <= u64(system.ram_bytes)
}

workspace_stage_log :: proc(system: ^Machine, address: u32, path: string, version: u32) {
	start := address + WORKSPACE_LOG_OFFSET
	copy(system.ram[start:][:len(path)], path)
	system.ram[start + u32(len(path))] = 0
	workspace_word(system, start + WORKSPACE_PATH_BYTES, version)
	cpu.cons32_cpu_snoop_ram_write(system.cpu_state, start, WORKSPACE_PATH_BYTES + 4)
}

workspace_log_reply :: proc(system: ^Machine, address: u32) -> (Workspace_Log, bool) {
	if !workspace_has_log(system, address) {
		return {}, false
	}
	start := address + WORKSPACE_LOG_OFFSET
	path := system.ram[start:][:WORKSPACE_PATH_BYTES]
	end := bytes.index_byte(path, 0)
	if end <= 0 {
		return {}, false
	}
	start += WORKSPACE_PATH_BYTES
	version, _ := peek_ram_word(system, start + 4)
	result, _ := peek_ram_word(system, start + 8)
	length, _ := peek_ram_word(system, start + 12)
	flags, _ := peek_ram_word(system, start + 16)
	return {string(path[:end]), i32(result), version, length, flags != 0}, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
