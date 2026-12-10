/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

@(test)
disk_snapshot_replays_only_the_outstanding_media_response :: proc(t: ^testing.T) {
	m: Machine
	if !testing.expect(t, init(&m)) {
		return
	}
	defer destroy(&m)
	d := &m.devices[0]
	saved := make([]u8, snapshot_size(&m))
	defer delete(saved)

	// A v17 in-flight image read had a countdown and three reserved-zero backend words.
	testing.expect_value(t, cpu.cons32_disk_service(d, 32), u32(1))
	disk_write(t, d, 520, 1)
	for _ in 0 ..< 5 {
		cpu.cons32_devices_tick(d)
	}
	testing.expect(t, save_snapshot(&m, saved))
	v17 := legacy_snapshot_fixture(saved, 17, cpu.DEVICE_BYTES)
	defer delete(v17)
	dev_start := len(v17) - len(m.devices)
	v17[dev_start + cpu.REGISTER_OFFSET + 4 * 16] = 0
	testing.expect(t, restore_snapshot(&m, v17))
	for _ in 0 ..< 26 {
		cpu.cons32_devices_tick(d)
	}
	testing.expect_value(t, inspect_io(&m).disk_status, u32(1))
	cpu.cons32_devices_tick(d)
	testing.expect_value(t, inspect_io(&m).disk_status, u32(2))

	disk_write(t, d, 520, 0)
	testing.expect_value(t, cpu.cons32_disk_service(d, max(u32)), u32(1))
	disk_write(t, d, 520, 1)
	lba, tag: u32
	testing.expect_value(t, cpu.cons32_disk_request(d, &lba, &tag, nil), u32(1))
	reply: [512]u8
	reply[0] = 123
	testing.expect_value(t, cpu.cons32_disk_reply(d, 1, lba, tag, 1, &reply[0]), u32(1))
	testing.expect(t, save_snapshot(&m, saved))
	cpu.cons32_devices_tick(d)
	testing.expect(t, restore_snapshot(&m, saved))
	testing.expect_value(t, cpu.cons32_disk_request(d, &lba, &tag, nil), u32(0))
	testing.expect_value(t, inspect_io(&m).disk_status, u32(1))
	cpu.cons32_devices_tick(d)
	testing.expect_value(t, inspect_io(&m).disk_status, u32(2))
	testing.expect_value(t, m.devices[cpu.DISK_OFFSET], u8(123))
	delete(v17)
	v17 = legacy_snapshot_fixture(saved, 17, cpu.DEVICE_BYTES)
	testing.expect(t, !restore_snapshot(&m, v17))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
