/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package main

import "core:fmt"
import "core:mem"
import "core:os"
import "core:strconv"
import "core:strings"
import "cons32:microcode"
import "cons32:simulator/machine"

Game :: struct {
	m: machine.Machine,
	control, decide, render, editor: u32,
	output: string,
	named: u32,
	trace: bool,
}

row :: proc(g: ^Game, x, y, width: int) -> string {
	buffer := make([]byte, width, context.temp_allocator)
	for &v, i in buffer {
		c := machine.read_glyph_cell(&g.m, x+i, y) & 0xfff
		v = byte(c) if c >= 32 && c <= 126 else ' '
	}
	return strings.trim_space(string(buffer))
}

send :: proc(g: ^Game, text: string) {
	_, ok := machine.type_text(&g.m, text)
	assert(ok)
}

wait_glyph :: proc(g: ^Game, y: int, value: string) {
	for _ in 0 ..< 2000 {
		_, why := machine.run_until(&g.m, 500_000)
		assert(why == .Budget)
		if strings.contains(row(g, 0, y, 128), value) {
			return
		}
	}
	panic("missing game screen")
}

named_call :: proc(g: ^Game) {
	args := machine.read_data_stack(&g.m, 9)
	defer delete(args)
	obj, err := machine.read_memory(&g.m, args[4]-2, 3, 4)
	assert(err == .None && (obj[0] & 255) == 1)
	defer delete(obj)
	name, string_error := machine.read_memory(&g.m, obj[2]-2, 3, 4)
	assert(string_error == .None && (name[0] & 255) == 2 && name[2] <= 128)
	defer delete(name)
	chars, char_error := machine.read_memory(&g.m, obj[2]+10, int(name[2]), 4)
	assert(char_error == .None)
	defer delete(chars)
	fmt.print("call ")
	for c in chars {
		fmt.printf("%c", rune(c))
	}
	fmt.println()
}

stop_at :: proc(g: ^Game, pc: u32) -> u64 {
	assert(machine.set_breakpoint(&g.m, pc))
	if g.trace {
		assert(machine.set_breakpoint(&g.m, g.named))
	}
	for _ in 0 ..< 500 {
		r, why := machine.run_until(&g.m, 32_000_000)
		if why == .Breakpoint {
			if g.trace && r.state.native.ir_address == g.named {
				named_call(g)
				continue
			}
			if g.trace {
				assert(machine.clear_breakpoint(&g.m, g.named))
			}
			assert(r.state.native.ir_address == pc)
			assert(machine.clear_breakpoint(&g.m, pc))
			return r.state.clocks
		}
		assert(why == .Budget)
	}
	panic("game did not reach expected function")
}

reset_samples :: proc(g: ^Game) {
	state := make([]byte, machine.snapshot_size(&g.m))
	defer delete(state)
	assert(machine.save_snapshot(&g.m, state) && machine.restore_snapshot(&g.m, state))
}

profile :: proc(g: ^Game, phase: string) {
	p, ok := machine.hotspot_read(&g.m)
	assert(ok)
	path := fmt.tprintf("%s/%s.pcs", g.output, phase)
	assert(os.write_entire_file(path, mem.slice_to_bytes(p.pcs)) == nil)
	fmt.printfln("samples %s %d %d %d", phase, p.samples, p.idle, p.unknown)

}

play :: proc(g: ^Game, policy: string, first: int) {
	reset_samples(g)
	for turn in first ..< first+12 {
		start := machine.inspect(&g.m).clocks
		send(g, "n")
		bot := stop_at(g, g.decide)
		g.trace = g.named != 0 && turn == first
		draw := stop_at(g, g.render)
		g.trace = false
		ready := stop_at(g, g.control)
		ticks := row(g, 90, 37, 32)
		assert(strings.has_prefix(ticks, fmt.tprintf("TICKS %d ", turn)))
		fmt.printfln("turn %s %d %d %d |%s|%s|%s|%s|%s|%s", policy, turn, ready-start, draw-bot,
		             row(g, 90, 12, 30), row(g, 90, 14, 30), row(g, 90, 32, 32),
		             row(g, 90, 34, 32), ticks, row(g, 90, 16, 30))
	}
	profile(g, policy)
}

main :: proc() {
	g := Game{output = os.args[1]}
	assert(machine.init(&g.m))
	defer machine.destroy(&g.m)
	kernel, err := os.read_entire_file("build/kernel.c32n", context.allocator)
	assert(err == nil && machine.load_native(&g.m, kernel))
	delete(kernel)
	assert(machine.load_disk_file(&g.m, fmt.tprintf("%s/disk.img", g.output)))
	words, read_error := os.read_entire_file(os.args[2], context.allocator)
	assert(read_error == nil)
	code, ok := microcode.read_image(words)
	assert(ok && machine.load_program(&g.m, &code))
	delete(words)
	machine.run_until(&g.m, 48_000_000)
	send(&g, "run robomaze\n")
	wait_glyph(&g, 23, "MAIN MENU")
	view, verr := machine.read_kernel_view(&g.m)
	assert(verr == .None)
	base: u32
	for t in view.tasks {
		if t.state != 0 {
			fmt.printfln("task %s %d", t.name, t.entry)
			if t.name == "ROBOMAZE" {
				base = t.entry
			}
		}
	}
	machine.destroy_kernel_view(&view)
	assert(base != 0)
	addresses := [4]^u32{&g.control, &g.decide, &g.render, &g.editor}
	for p, i in addresses {
		v, valid := strconv.parse_uint(os.args[i+3])
		assert(valid)
		p^ = base + u32(v)
	}
	verify := len(os.args) == 8 && os.args[7] == "verify"
	alternate := len(os.args) == 8 && os.args[7] == "seed217"
	if len(os.args) == 8 && !verify && !alternate {
		v, valid := strconv.parse_uint(os.args[7])
		assert(valid)
		g.named = base + u32(v)
	}
	send(&g, "n1")
	stop_at(&g, g.control)
	assert(strings.contains(row(&g, 45, 3, 38), "SEED  81"))
	if alternate {
		send(&g, "g217\n")
		stop_at(&g, g.render)
		stop_at(&g, g.control)
		assert(strings.contains(row(&g, 45, 3, 38), "SEED  217"))
	}
	if verify {
		verify_readers(&g)
		return
	}
	assert(machine.hotspot_start(&g.m, 16_000))
	play(&g, "starter", 1)
	start := machine.inspect(&g.m).clocks
	reset_samples(&g)
	send(&g, "t")
	review := stop_at(&g, g.editor)
	stack := machine.read_data_stack(&g.m, 4)
	assert(len(stack) == 4 && stack[1] % 4 == 0 && stack[1]/4 < 16)
	fmt.printfln("training %d genome %d", review-start, stack[1]/4)
	delete(stack)
	profile(&g, "training")
	wait_glyph(&g, 9, "LISP SOURCE EDITOR")
	apply := machine.inspect(&g.m).clocks
	machine.push_key(&g.m, 59, true)
	machine.push_key(&g.m, 59, false)
	applied := stop_at(&g, g.control)
	fmt.printfln("apply %d", applied-apply)
	assert(strings.contains(row(&g, 5, 47, 118), "compiled"))
	play(&g, "evolved", 13)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
