/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk_irq

import "core:fmt"
import "core:os"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

DISK_IRQ :: 1 << 3

advance :: proc(system: ^machine.Machine, clocks: u32) {
	_, reason := machine.run_until(system, clocks)
	assert(reason == .Budget)
}

on_screen :: proc(system: ^machine.Machine, text: string) -> bool {
	for row in 0 ..< 30 {
		line := machine.text_row(system, row)
		found := strings.contains(line, text)
		delete(line)
		if found {
			return true
		}
	}
	return false
}

wait_for_disk :: proc(system: ^machine.Machine) {
	for _ in 0 ..< 200 {
		advance(system, 100_000)
		io := machine.inspect_io(system)
		if io.disk_status == 1 && io.irq_enable & DISK_IRQ != 0 &&
		   machine.inspect(system).phase == .Interrupt_Wait {
			return
		}
	}
	panic("guest did not park while waiting for disk IRQ 3")
}

main :: proc() {
	system: machine.Machine
	assert(machine.init(&system))
	defer machine.destroy(&system)
	assert(machine.load_disk_file(&system, os.args[2]))
	code, err := os.read_entire_file(os.args[1], context.allocator)
	assert(err == nil && machine.load_native(&system, code))
	defer delete(code)
	advance(&system, 48_000_000)
	devices := &system.devices[0]
	assert(cpu.cons32_disk_service(devices, max(u32)) == 1)
	_, ok := machine.type_text(&system, "cat /README.TXT\n")
	assert(ok)
	wait_for_disk(&system)
	before, view_error := machine.read_kernel_info(&system)
	assert(view_error == .None)
	advance(&system, 3_200_000) // Hold the medium for 200 ms while the scheduler runs.
	after, after_error := machine.read_kernel_info(&system)
	assert(after_error == .None && after.ticks > before.ticks)
	assert(machine.inspect_io(&system).disk_status == 1)
	state := make([]u8, machine.snapshot_size(&system))
	defer delete(state)
	assert(machine.save_snapshot(&system, state) && machine.restore_snapshot(&system, state))

	delivered := false
	for _ in 0 ..< 400 {
		lba, tag: u32
		cmd := cpu.cons32_disk_request(devices, &lba, &tag, nil)
		if cmd != 0 {
			assert(cmd == 1)
			sector := &system.devices[cpu.DISK_OFFSET + int(lba) * 512]
			assert(cpu.cons32_disk_reply(devices, cmd, lba, tag, 1, sector) == 1)
		}
		advance(&system, 100_000)
		if on_screen(&system, "CONS-32 system disk") {
			delivered = true
			break
		}
	}
	assert(delivered, "file contents did not reach the shell")
	fmt.println("File read slept through 200 ms of media delay, restored, and resumed on disk IRQ")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
