package main

import "core:os"
import "cons32:microcode"
import "cons32:simulator/machine"

install_control_store :: proc(m: ^machine.Machine, path: string) {
	data, err := os.read_entire_file(path, context.allocator)
	assert(err == nil)
	defer delete(data)
	program, ok := microcode.read_image(data)
	assert(ok && machine.load_program(m, &program))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
