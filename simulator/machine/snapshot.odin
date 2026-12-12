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

// Snapshot v19 (spec/snapshots/format-v19.md): the header, RAM size, machine configuration, CPU
// block v8, RAM, ROM and the device payload of the configuration's graphics selection.
SNAPSHOT_HEADER :: "C32S\x13\x00\x00\x00"
// Byte 4 of the header is the version. Readers accept v12 to v19.
@(private)
SNAPSHOT_VERSION :: 19
@(private = "file")
SNAPSHOT_OLDEST :: 12
SNAPSHOT_CPU_PROFILE_WORD :: 41
// CPU block word 6,016, the bus contract: 8 with Graphics V1 and 9 with Graphics V2.
SNAPSHOT_CPU_CONTRACT_WORD :: 6016
// R follows the header and the configuration follows R (snapshot_config.odin).
SNAPSHOT_CPU_START :: 32
SNAPSHOT_CPU_END :: SNAPSHOT_CPU_START + 8 * cpu.CPU_SNAPSHOT_WORDS
// The end of RAM, the end of ROM and the size of a snapshot of a V1 machine with the default
// 16 MiB of RAM. snapshot_size gives the size for any machine.
SNAPSHOT_RAM_END :: SNAPSHOT_CPU_END + cpu.RAM_BYTES
SNAPSHOT_ROM_END :: SNAPSHOT_RAM_END + cpu.ROM_BYTES
SNAPSHOT_SIZE :: SNAPSHOT_ROM_END + cpu.DEVICE_BYTES
// A file older than v19 has no configuration, so its CPU block follows R, and the block has the
// length of its own version: v12 to v15, v16, then v17 and v18.
LEGACY_CPU_START :: 12
V15_CPU_WORDS :: 5552
V16_CPU_WORDS :: 5760
V18_CPU_WORDS :: 6016

// Where the parts of one snapshot lie in its file.
@(private = "file")
Snapshot_Layout :: struct {
	ram_bytes:                  u32,
	config:                     Machine_Config,
	cpu_start, ram_start, size: int,
	// v12 has stricter validation. Versions before v19 use shorter blocks.
	version:                    u8,
}

// The snapshot size for this machine's RAM and configuration: 179,296 + R + the device bytes.
snapshot_size :: proc(machine: ^Machine) -> int {
	return SNAPSHOT_CPU_END + int(machine.ram_bytes) + cpu.ROM_BYTES + len(machine.devices)
}

// Writes a v19 image of the machine and its configuration.
save_snapshot :: proc(machine: ^Machine, data: []byte) -> bool {
	if len(data) != snapshot_size(machine) {
		return false
	}

	words: [cpu.CPU_SNAPSHOT_WORDS]u64
	cpu.cons32_cpu_save(machine.cpu_state, &words[0])
	copy(data, string(SNAPSHOT_HEADER))
	endian.put_u32(data[len(SNAPSHOT_HEADER):SNAPSHOT_CONFIG_START], .Little, machine.ram_bytes)
	put_snapshot_config(data, machine.config)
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

// Restores a v19 snapshot with the machine's RAM size and configuration, and on a V1 machine also
// a v12 to v18 snapshot, which is read as the v19 image of the same machine and never rewritten.
// A V2 machine refuses every file older than v19, since those hold V1 graphics. The order is that
// of the plan: header and version, a configuration cons32_devices_bytes accepts, equality with
// the machine's, the file length, the payload's configuration words, the staged CPU block, the
// joint check and then the copy. A rejected snapshot leaves the machine unchanged.
restore_snapshot :: proc(machine: ^Machine, data: []byte) -> bool {
	layout, ok := snapshot_layout(data)
	if !ok || layout.ram_bytes != machine.ram_bytes || layout.config != machine.config ||
	   len(data) != layout.size {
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
	if stated, stated_ok := device_config(devices); !stated_ok || stated != layout.config {
		return false
	}
	words: [cpu.CPU_SNAPSHOT_WORDS]u64
	if !snapshot_cpu_words(data, layout, &words) {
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

// Reads the file's CPU block as CPU block v8. An older block is shorter: the words it lacks are
// zero, and the bus contract is 8, the only one a file older than v19 can hold. False when the
// block breaks a rule of its own version.
@(private = "file")
snapshot_cpu_words :: proc(
	data: []byte,
	layout: Snapshot_Layout,
	words: ^[cpu.CPU_SNAPSHOT_WORDS]u64,
) -> bool {
	stored := words[:(layout.ram_start - layout.cpu_start) / 8]
	for &word, index in stored {
		word, _ = endian.get_u64(data[layout.cpu_start + index * 8:][:8], .Little)
	}
	if layout.version == SNAPSHOT_OLDEST && !legacy_cpu_block(stored) {
		return false
	}
	if layout.version == 16 && !legacy_v16_list_block(stored) {
		return false
	}
	if layout.version < SNAPSHOT_VERSION {
		words[SNAPSHOT_CPU_CONTRACT_WORD] = 8
	}
	return true
}

// A message that names both sizes when the snapshot that starts with data is for a RAM size other
// than the machine's, or "" otherwise. The message is allocated with context.temp_allocator.
snapshot_ram_mismatch :: proc(machine: ^Machine, data: []byte) -> string {
	ram_bytes, ok := snapshot_ram_bytes(data)
	if !ok || ram_bytes == machine.ram_bytes {
		return ""
	}
	return fmt.tprintf(
		"snapshot RAM is %d bytes but the machine has %d bytes",
		ram_bytes,
		machine.ram_bytes,
	)
}

// A message that names both configurations when the snapshot that starts with data is for a
// machine of the other graphics selection or of other TRAM or VRAM sizes, or "" otherwise, also
// when the file states no valid configuration. Allocated with context.temp_allocator.
snapshot_config_mismatch :: proc(machine: ^Machine, data: []byte) -> string {
	_, version_ok := snapshot_version(data)
	config, config_ok := snapshot_config(data)
	if !version_ok || !config_ok || config == machine.config {
		return ""
	}
	return fmt.tprintf(
		"snapshot graphics is %s but the machine is %s",
		config_name(config),
		config_name(machine.config),
	)
}

// The version of a snapshot whose header is one the reader accepts.
@(private = "file")
snapshot_version :: proc(data: []byte) -> (u8, bool) {
	if len(data) < len(SNAPSHOT_HEADER) {
		return 0, false
	}
	version := data[4]
	return version,
		string(data[:4]) == SNAPSHOT_HEADER[:4] && string(data[5:8]) == SNAPSHOT_HEADER[5:8] &&
		version >= SNAPSHOT_OLDEST && version <= SNAPSHOT_VERSION
}

// R from the first twelve bytes of a snapshot of an accepted version, when it is a valid RAM size.
@(private = "file")
snapshot_ram_bytes :: proc(data: []byte) -> (u32, bool) {
	if _, ok := snapshot_version(data); !ok || len(data) < len(SNAPSHOT_HEADER) + 4 {
		return 0, false
	}
	ram_bytes, _ := endian.get_u32(data[len(SNAPSHOT_HEADER):][:4], .Little)
	return ram_bytes, ram_size_valid(ram_bytes)
}

// Reads the version, RAM size and configuration from the start of a snapshot.
@(private = "file")
snapshot_layout :: proc(data: []byte) -> (Snapshot_Layout, bool) {
	ram_bytes, ram_ok := snapshot_ram_bytes(data)
	config, config_ok := snapshot_config(data)
	if !ram_ok || !config_ok {
		return {}, false
	}
	version := data[4]
	cpu_start, device_bytes := SNAPSHOT_CPU_START, config_device_bytes(config)
	if version < SNAPSHOT_VERSION {
		cpu_start, device_bytes = LEGACY_CPU_START, legacy_device_bytes(version)
	}
	ram_start := cpu_start + 8 * snapshot_cpu_word_count(version)
	return {
		ram_bytes = ram_bytes,
		config = config,
		cpu_start = cpu_start,
		ram_start = ram_start,
		size = ram_start + int(ram_bytes) + cpu.ROM_BYTES + device_bytes,
		version = version,
	}, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
