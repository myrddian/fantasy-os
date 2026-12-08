/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package main

import "core:fmt"
import "core:os"
import "cons32:microcode"
import "cons32:simulator/machine"

BASE :: 0x4000
BITS :: 0x3000

Case :: struct {
	value, used, word0, word1: u32,
	hit: bool,
}

literal :: proc(image: ^[dynamic]byte, value: u32) {
	append(image, 0xfe, 1, byte(value), byte(value >> 8), byte(value >> 16), byte(value >> 24))
}

check_case :: proc(program: ^microcode.Program, c: Case) {
	m: machine.Machine
	assert(machine.init(&m))
	defer machine.destroy(&m)
	image := make([dynamic]byte)
	defer delete(image)
	append(&image, 0x43, 0x33, 0x32, 0x4e, 6, 0, 0, 0)
	inputs := [5]u32{1234, BASE, c.used, BITS, c.value}
	for value in inputs {
		literal(&image, value)
	}
	append(&image, 0x39, 20, 0, 0)
	assert(machine.load_native(&m, image[:]) && machine.load_program(&m, program))
	assert(machine.write_memory(&m, BITS, {c.word0, c.word1}, 4) == .None)
	if c.hit {
		assert(machine.write_memory(&m, c.value-1, {0xcafe1234, 0xda7a5678}, 4) == .None)
	}
	for _ in 0 ..< 5 {
		machine.step_native(&m)
	}
	machine.run_until(&m, 5)
	state := make([]byte, machine.snapshot_size(&m))
	defer delete(state)
	assert(machine.save_snapshot(&m, state))
	for pass in 0 ..< 2 {
		if pass == 1 {
			assert(machine.restore_snapshot(&m, state))
		}
		_, why := machine.run_until(&m, 1000)
		stack := machine.read_data_stack(&m, 6)
		assert(why == .Halted && len(stack) == 4 && stack[0] == u32(c.hit) && stack[3] == 1234)
		assert(stack[1] == (0xda7a5678 if c.hit else 0) && stack[2] == (0xcafe1234 if c.hit else 0))
		delete(stack)
	}
}

main :: proc() {
	data, err := os.read_entire_file(os.args[1], context.allocator)
	assert(err == nil)
	defer delete(data)
	program, ok := microcode.read_image(data)
	assert(ok)
	cases := []Case{
		{BASE+1, 1, 1, 0, true}, {BASE+9, 2, 2, 0, true},
		{BASE+31*8+1, 32, 0x80000000, 0, true}, {BASE+32*8+1, 33, 0, 1, true},
		{BASE+63*8+1, 64, 0, 0x80000000, true}, {BASE+1, 0, 1, 0, false},
		{BASE+1, 1, 0, 0, false}, {BASE+9, 1, 3, 0, false},
		{BASE+31*8+1, 32, 0x7fffffff, 0, false}, {BASE+32*8+1, 33, 1, 0, false},
		{BASE-7, 64, 0xffffffff, 0xffffffff, false}, {3, 64, 0xffffffff, 0xffffffff, false},
		{0, 64, 1, 0, false}, {BASE+2, 64, 1, 0, false}, {BASE+5, 64, 1, 0, false},
		{0xfffffff9, 64, 1, 0, false},
	}
	for c in cases {
		check_case(&program, c)
	}
	fmt.printfln("%d cases passed, including mid-instruction snapshot replay", len(cases))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
