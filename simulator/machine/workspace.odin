package machine

import "core:encoding/endian"
import cpu "cons32:simulator/bindings"

WORKSPACE_PATH_BYTES :: 256
WORKSPACE_READ_BYTES :: 2048
WORKSPACE_UPLOAD_BYTES :: 262144
WORKSPACE_ENTRY_BYTES :: 52

WORKSPACE_MAGIC :: 0x31575343
WORKSPACE_INFO_WORD :: 15
FS_ACTIVE_INFO_WORD :: 16
WORKSPACE_HEADER_BYTES :: 40
WORKSPACE_DATA_OFFSET :: WORKSPACE_HEADER_BYTES + WORKSPACE_PATH_BYTES
WORKSPACE_UPLOAD_OFFSET :: WORKSPACE_DATA_OFFSET + WORKSPACE_READ_BYTES

Workspace_State :: enum u32 { Idle, Requested, Running, Done }
Workspace_Operation :: enum u32 { List = 1, Read, Write }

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
