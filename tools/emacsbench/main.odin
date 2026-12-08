/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package emacsbench

import "core:fmt"
import "core:os"
import "core:strings"
import "cons32:simulator/machine"

CLOCKS_PER_MS :: 16_000
MODE_ROW :: 28

snapshot :: proc(m: ^machine.Machine) -> []byte {
	state := make([]byte, machine.snapshot_size(m))
	assert(machine.save_snapshot(m, state))
	return state
}

// Poll at 1 ms guest intervals until the key is reflected in both the text and hardware cursor.
action :: proc(m: ^machine.Machine, keys: string, column, row: int) -> u64 {
	buffer: [80]byte
	mode := fmt.bprintf(buffer[:], " EMACS  /WORK/LARGE   Col %d", column)
	start := machine.inspect(m).clocks
	_, accepted := machine.type_text(m, keys)
	assert(accepted)
	for _ in 0 ..< 20_000 {
		result, reason := machine.run_until(m, CLOCKS_PER_MS)
		assert(reason == .Budget)
		if result.state.phase != .Interrupt_Wait {
			continue
		}
		x, y := machine.cursor_position(m)
		if x == column && y == row {
			text := machine.text_row(m, MODE_ROW)
			complete := strings.has_suffix(text, mode)
			delete(text)
			if complete {
				return result.state.clocks - start
			}
		}
	}
	panic("editor did not finish redisplay")
}

report :: proc(name: string, clocks: u64, actions: int) {
	fmt.printfln("%-24s %d clocks / %d = %.2f ms/action",
	             name, clocks, actions, f64(clocks) / (CLOCKS_PER_MS * f64(actions)))
}

main :: proc() {
	if len(os.args) != 3 {
		panic("usage: cons32-emacsbench KERNEL DISK")
	}
	m: machine.Machine
	assert(machine.init(&m))
	defer machine.destroy(&m)
	assert(machine.load_disk_file(&m, os.args[2]))
	kernel, err := os.read_entire_file(os.args[1], context.allocator)
	assert(err == nil)
	defer delete(kernel)
	assert(machine.load_native(&m, kernel))
	_, reason := machine.run_until(&m, 48_000_000)
	assert(reason == .Budget)
	report("launch", action(&m, "run emacs /WORK/LARGE\n", 0, 0), 1)
	ready := snapshot(&m)
	defer delete(ready)

	total: u64
	for i in 1 ..= 60 {
		clocks := action(&m, "x", i, 0)
		if i == 1 {
			report("first insert", clocks, 1)
		}
		total += clocks
		if i % 12 == 0 {
			report(fmt.tprintf("inserts %d-%d", i - 11, i), total, 12)
			total = 0
		}
		if i == 12 {
			typed := snapshot(&m)
			for j in 1 ..= 12 {
				total += action(&m, "\x02", 12 - j, 0)
			}
			report("Ctrl-B", total, 12)
			total = 0
			assert(machine.restore_snapshot(&m, typed))
			delete(typed)
		}
	}
	assert(machine.restore_snapshot(&m, ready))
	report("12 queued letters", action(&m, "xxxxxxxxxxxx", 12, 0), 1)
	assert(machine.restore_snapshot(&m, ready))
	report("Ctrl-N", action(&m, "\x0e", 0, 1), 1)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
