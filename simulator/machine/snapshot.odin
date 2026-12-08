/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:fmt"
import "core:mem"
import cpu "cons32:simulator/bindings"

// Snapshot v18 (spec/snapshots/format-v18.md): the header, RAM size, CPU block v7, RAM, ROM and
// the device payload with the sequencer suffix.
SNAPSHOT_HEADER :: "C32S\x12\x00\x00\x00"
// Byte 4 of the header is the version. Readers accept v12 to v18.
@(private = "file")
SNAPSHOT_VERSION :: 18
@(private = "file")
SNAPSHOT_OLDEST :: 12
SNAPSHOT_CPU_PROFILE_WORD :: 41
SNAPSHOT_CPU_START :: len(SNAPSHOT_HEADER) + 4
SNAPSHOT_CPU_END :: SNAPSHOT_CPU_START + 8 * cpu.CPU_SNAPSHOT_WORDS
// The end of RAM, the end of ROM and the size of a snapshot of a machine with the default
// 16 MiB of RAM. snapshot_size gives the size for any machine.
SNAPSHOT_RAM_END :: SNAPSHOT_CPU_END + cpu.RAM_BYTES
SNAPSHOT_ROM_END :: SNAPSHOT_RAM_END + cpu.ROM_BYTES
SNAPSHOT_SIZE :: SNAPSHOT_ROM_END + cpu.DEVICE_BYTES
V15_CPU_WORDS :: 5552
LEGACY_CPU_END :: SNAPSHOT_CPU_START + 8 * V15_CPU_WORDS
V16_CPU_END :: SNAPSHOT_CPU_START + 8 * 5760

// Where the parts of one snapshot lie in its file.
@(private = "file")
Snapshot_Layout :: struct {
	ram_bytes:                  u32,
	cpu_start, ram_start, size: int,
	// v12 has stricter validation. Versions before v17 use shorter blocks.
	version:                    u8,
	legacy_cpu:                 bool,
}

// The snapshot size for this machine's RAM.
snapshot_size :: proc(machine: ^Machine) -> int {
	return SNAPSHOT_CPU_END + int(machine.ram_bytes) + cpu.ROM_BYTES + cpu.DEVICE_BYTES
}

save_snapshot :: proc(machine: ^Machine, data: []byte) -> bool {
	if len(data) != snapshot_size(machine) {
		return false
	}

	words: [cpu.CPU_SNAPSHOT_WORDS]u64
	cpu.cons32_cpu_save(machine.cpu_state, &words[0])
	copy(data, string(SNAPSHOT_HEADER))
	endian.put_u32(data[len(SNAPSHOT_HEADER):SNAPSHOT_CPU_START], .Little, machine.ram_bytes)
	for word, index in words {
		offset := SNAPSHOT_CPU_START + index * 8
		endian.put_u64(data[offset:offset + 8], .Little, word)
	}
	ram_end := SNAPSHOT_CPU_END + len(machine.ram)
	copy(data[SNAPSHOT_CPU_END:ram_end], machine.ram)
	copy(data[ram_end:ram_end + cpu.ROM_BYTES], machine.rom)
	copy(data[ram_end + cpu.ROM_BYTES:], machine.devices)
	return true
}

// Restores a v12 through v18 snapshot of the machine's RAM size. A rejected snapshot leaves the
// machine unchanged.
restore_snapshot :: proc(machine: ^Machine, data: []byte) -> bool {
	layout, ok := snapshot_layout(data)
	if !ok || layout.ram_bytes != machine.ram_bytes || len(data) != layout.size {
		return false
	}
	ram_end := layout.ram_start + int(layout.ram_bytes)
	devices := data[ram_end + cpu.ROM_BYTES:]
	converted: []byte
	defer delete(converted)
	if layout.version < 16 {
		converted, ok = legacy_device_payload(devices, layout.version)
		if !ok {
			return false
		}
		devices = converted
	}
	if layout.version < 18 && !legacy_disk_state(devices) {
		return false
	}
	words: [cpu.CPU_SNAPSHOT_WORDS]u64
	word_count := (layout.ram_start - layout.cpu_start) / 8
	for &word, index in words[:word_count] {
		offset := layout.cpu_start + index * 8
		word, _ = endian.get_u64(data[offset:offset + 8], .Little)
	}
	if layout.legacy_cpu && !legacy_cpu_block(words[:word_count]) {
		return false
	}
	if layout.version == 16 && !legacy_v16_list_block(words[:word_count]) {
		return false
	}
	state_bytes := int(cpu.cons32_cpu_size())
	staged, err := mem.alloc(state_bytes, int(cpu.cons32_cpu_alignment()), machine.allocator)
	if err != nil {
		return false
	}
	defer mem.free(staged, machine.allocator)
	if cpu.cons32_cpu_restore(staged, &words[0]) == 0 ||
	   cpu.cons32_machine_state_valid(staged, &devices[0], layout.ram_bytes) == 0 {
		return false
	}
	mem.copy(machine.cpu_state, staged, state_bytes)
	copy(machine.ram, data[layout.ram_start:ram_end])
	copy(machine.rom, data[ram_end:ram_end + cpu.ROM_BYTES])
	copy(machine.devices, devices)
	profile_clear(machine)
	hotspot_restart(machine)
	return true
}

// A message that names both sizes when the snapshot that starts with data is for a RAM size other
// than the machine's, or "" otherwise. The message is allocated with context.temp_allocator.
snapshot_ram_mismatch :: proc(machine: ^Machine, data: []byte) -> string {
	layout, ok := snapshot_layout(data)
	if !ok || layout.ram_bytes == machine.ram_bytes {
		return ""
	}
	return fmt.tprintf(
		"snapshot RAM is %d bytes but the machine has %d bytes",
		layout.ram_bytes,
		machine.ram_bytes,
	)
}

// Reads the version and RAM size from the start of a snapshot.
@(private = "file")
snapshot_layout :: proc(data: []byte) -> (Snapshot_Layout, bool) {
	if len(data) < SNAPSHOT_CPU_START {
		return {}, false
	}
	version := data[4]
	if string(data[:4]) != SNAPSHOT_HEADER[:4] || string(data[5:8]) != SNAPSHOT_HEADER[5:8] ||
	   version < SNAPSHOT_OLDEST || version > SNAPSHOT_VERSION {
		return {}, false
	}
	ram_bytes, _ := endian.get_u32(data[len(SNAPSHOT_HEADER):SNAPSHOT_CPU_START], .Little)
	if !ram_size_valid(ram_bytes) {
		return {}, false
	}
	device_bytes := legacy_device_bytes(version)
	ram_start := LEGACY_CPU_END
	if version == 16 {
		ram_start = V16_CPU_END
	} else if version >= 17 {
		ram_start = SNAPSHOT_CPU_END
	}
	return {
		ram_bytes = ram_bytes,
		cpu_start = SNAPSHOT_CPU_START,
		ram_start = ram_start,
		size = ram_start + int(ram_bytes) + cpu.ROM_BYTES + device_bytes,
		version = version,
		legacy_cpu = version == SNAPSHOT_OLDEST,
	}, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
