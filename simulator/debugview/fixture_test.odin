/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "core:fmt"
import "core:os"
import "core:testing"
import "cons32:simulator/machine"

// Test machines. The images are built by `make test-debugview` before the tests run: the
// fixtures in tests/debugview, the kernel, its object and the system disk. Paths are relative to the
// repository root, where make runs the tests.

@(private)
KERNEL_IMAGE :: "build/kernel.c32n"
@(private)
SYSTEM_DISK :: "build/system.img"
@(private)
KERNEL_OBJECT :: "build/kernel.o"

// The path of an assembled fixture from tests/debugview.
@(private)
fixture :: proc(name: string) -> string {
	return fmt.tprintf("build/debugview/%s.c32n", name)
}

// Initializes system and loads the image at path. with_disk first loads the system disk, as the
// desktop's --disk does.
@(private)
open_image :: proc(
	t: ^testing.T,
	system: ^machine.Machine,
	path: string,
	with_disk := false,
	loc := #caller_location,
) -> bool {
	if !testing.expect(t, machine.init(system), loc = loc) {
		return false
	}
	if with_disk && !testing.expect(t, machine.load_disk_file(system, SYSTEM_DISK), loc = loc) {
		return false
	}
	data, error := os.read_entire_file(path, context.temp_allocator)
	if !testing.expectf(t, error == nil, "%s: %v", path, error, loc = loc) {
		return false
	}
	return testing.expect(t, machine.load_native(system, data), loc = loc)
}

@(private)
pc :: proc(v: ^Debug_View) -> u32 {
	return machine.inspect(v.machine).native.ir_address
}

// step_over and run_to as the desktop drives them: a pending target is serviced by advance,
// frame by frame, until it stops.
@(private)
over :: proc(v: ^Debug_View) -> Stop {
	return settle(v, step_over(v))
}

@(private)
to :: proc(v: ^Debug_View, address: u32) -> Stop {
	return settle(v, run_to(v, address))
}

@(private)
settle :: proc(v: ^Debug_View, started: Stop, frames := 1000) -> Stop {
	if started != .Running {
		return started
	}
	for _ in 0..<frames {
		if stop := advance(v, 100_000); stop != .Budget {
			return stop
		}
	}
	return .Budget
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
