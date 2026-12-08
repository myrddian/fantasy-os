/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:os"
import "core:strings"
import "core:testing"
import cpu "cons32:simulator/bindings"

// The disk window of peripherals v8: the sector buffer, then LBA, STATUS and COMMAND.
@(private = "file")
DISK_WINDOW :: 0xF0054000
@(private = "file")
MIB_8 :: 8 * 1024 * 1024
@(private = "file")
MIB_10 :: 10 * 1024 * 1024
@(private = "file")
MIB_32 :: 32 * 1024 * 1024

// Makes a scratch directory for one test. The caller removes it with os.remove_all.
@(private = "file")
scratch_directory :: proc(t: ^testing.T) -> (string, bool) {
	temp, temp_error := os.temp_directory(context.temp_allocator)
	if !testing.expect_value(t, temp_error, nil) {
		return "", false
	}
	path, error := os.make_directory_temp(temp, "cons32-disk-*", context.temp_allocator)
	return path, testing.expect_value(t, error, nil)
}

// Writes a file of size bytes whose first and last bytes are 5A and A5.
@(private = "file")
write_image :: proc(t: ^testing.T, path: string, size: int) -> bool {
	data := make([]byte, size)
	defer delete(data)
	data[0], data[size - 1] = 0x5A, 0xA5
	return testing.expect_value(t, os.write_entire_file(path, data), nil)
}

@(private)
disk_write :: proc(t: ^testing.T, devices: ^u8, offset, value: u32) {
	reply := cpu.cons32_devices_bus(devices, .Write, DISK_WINDOW + offset, value, 15)
	testing.expectf(t, reply & cpu.BUS_READY != 0 && reply & cpu.BUS_ERROR == 0, "write %x", offset)
}

@(test)
medium_is_32_mib :: proc(t: ^testing.T) {
	testing.expect_value(t, DISK_BYTES, MIB_32)
	testing.expect_value(t, cpu.DEVICE_BYTES, 40_294_272)
}

// A 32 MiB image loads whole, and an 8 MiB image, the medium of peripherals v6, is refused.
@(test)
disk_file_sizes :: proc(t: ^testing.T) {
	directory, ok := scratch_directory(t)
	if !ok {
		return
	}
	defer os.remove_all(directory)
	full := strings.concatenate({directory, "/full.img"}, context.temp_allocator)
	small := strings.concatenate({directory, "/small.img"}, context.temp_allocator)
	if !write_image(t, full, MIB_32) || !write_image(t, small, MIB_8) {
		return
	}

	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	disk := system.devices[cpu.DISK_OFFSET:][:DISK_BYTES]
	testing.expect(t, load_disk_file(&system, full))
	testing.expect(t, disk[0] == 0x5A && disk[MIB_32 - 1] == 0xA5)
	disk[0] = 0x11
	testing.expect(t, !load_disk_file(&system, small))
	testing.expect_value(t, disk[0], 0x11)

	// load_disk_file prints this message and refuses the file before load_disk sees it. The
	// integration tests check the printed message; this checks the refusal leaves the medium alone.
	odd := make([]byte, MIB_10)
	defer delete(odd)
	testing.expect(t, !load_disk(&system, odd))
	testing.expect_value(t, disk[0], 0x11)
	message := disk_size_message("odd.img", MIB_10)
	testing.expectf(t, strings.contains(message, "is 10485760 bytes, but it must be 33554432 bytes (32 MiB)"),
	                "message %q", message)
	message = disk_size_message("big.img", MIB_32 + 1)
	testing.expectf(t, strings.contains(message, "more than 33554432"), "message %q", message)
}

// A write to LBA 40,000, beyond the old 8 MiB medium, reaches sector 40,000 of the exported file.
@(test)
disk_export_is_32_mib :: proc(t: ^testing.T) {
	directory, ok := scratch_directory(t)
	if !ok {
		return
	}
	defer os.remove_all(directory)
	path := strings.concatenate({directory, "/out.img"}, context.temp_allocator)

	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	devices := &system.devices[0]
	disk_write(t, devices, 0, 0x44332211)
	disk_write(t, devices, 508, 0x88776655)
	disk_write(t, devices, 512, 40_000)
	disk_write(t, devices, 520, 2)
	for _ in 0 ..< 32 {
		cpu.cons32_devices_tick(devices)
	}
	testing.expect_value(t, cpu.cons32_devices_bus(devices, .Read, DISK_WINDOW + 516, 0, 15),
	                     cpu.BUS_READY | 2)
	if !testing.expect(t, save_disk_file(&system, path)) {
		return
	}

	data, error := os.read_entire_file(path, context.allocator)
	defer delete(data)
	if !testing.expect_value(t, error, nil) || !testing.expect_value(t, len(data), 33_554_432) {
		return
	}
	sector := data[40_000 * 512:][:512]
	testing.expect_value(t, string(sector[:4]), "\x11\x22\x33\x44")
	testing.expect_value(t, string(sector[508:]), "\x55\x66\x77\x88")
}

// A v11 snapshot carries the whole 32 MiB medium.
@(test)
snapshot_carries_32_mib_medium :: proc(t: ^testing.T) {
	system, fork: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	if !testing.expect(t, init(&fork)) {
		return
	}
	defer destroy(&fork)
	disk := system.devices[cpu.DISK_OFFSET:][:DISK_BYTES]
	disk[40_000 * 512], disk[MIB_32 - 1] = 0x3C, 0xC3

	snapshot := make([]byte, snapshot_size(&system))
	defer delete(snapshot)
	testing.expect_value(t, len(snapshot), 57_250_700)
	testing.expect(t, save_snapshot(&system, snapshot))
	testing.expect_value(t, string(snapshot[:8]), "C32S\x12\x00\x00\x00")
	if !testing.expect(t, restore_snapshot(&fork, snapshot)) {
		return
	}
	restored := fork.devices[cpu.DISK_OFFSET:][:DISK_BYTES]
	testing.expect(t, restored[40_000 * 512] == 0x3C && restored[MIB_32 - 1] == 0xC3)
	testing.expect(t, string(fork.devices) == string(system.devices))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
