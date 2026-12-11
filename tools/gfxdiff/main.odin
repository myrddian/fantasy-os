/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package gfxdiff

import "core:fmt"
import "core:os"
import "core:strconv"
import "cons32:simulator/machine"

// cons32-gfxdiff, the LIBGFX identity check (spec/abi/libgfx-v3.md, The identity rule; Graphics
// V2 Stage 7 rulings L3 and L4). It boots one disk on a V1 machine and on a V2 machine and, at
// each guest checkpoint, compares the frames cons32_video_compose returns for the two. The V1
// machine is the oracle. Exit 0 when every checkpoint matches, 1 at the first difference or
// missed checkpoint, 2 on a usage or setup error.

USAGE :: "Usage: cons32-gfxdiff [--minimum] [--self] [--skew-second] KERNEL.c32n DISK.img COUNT"
CHECKPOINT_BASE :: u32(0x4758_0000)
CHECKPOINT_END :: u32(0x4758_FFFF)
CHECKPOINT_LIMIT :: 0x7FFE
// A guest sets this bit in a checkpoint's word when the picture there may be of one colour, which
// the harness otherwise refuses to compare (compare.odin).
UNIFORM_FLAG :: u32(0x0000_8000)
// --skew-second sets this bit in the second machine's answers only, a test of the harness itself.
SKEW_FLAG :: u32(0x0001_0000)
VBLANK_LIMIT :: 3600
// Vertical blanks a V2 machine may take, after its checkpoint, to publish what it has committed.
SETTLE_LIMIT :: 600

Options :: struct {
	minimum, self, skew: bool,
	kernel, disk:        string,
	count:               int,
}

Pair :: struct {
	first, second: machine.Machine,
	a, b:          Frame,
	skew:          bool,
}

main :: proc() {
	options, ok := parse_options(os.args[1:])
	if !ok {
		fmt.eprintln(USAGE)
		os.exit(2)
	}
	pair: Pair
	if !start_pair(&pair, options) {
		os.exit(2)
	}
	defer stop_pair(&pair)
	if !run_checkpoints(&pair, options.count) {
		os.exit(1)
	}
	second := "a second V1 machine" if options.self else machine.config_text(pair.second.config)
	fmt.printfln("gfxdiff: %d checkpoints identical, V1 against %s", options.count, second)
}

parse_options :: proc(args: []string) -> (options: Options, ok: bool) {
	positional: [dynamic]string
	defer delete(positional)
	for arg in args {
		switch arg {
		case "--minimum":
			options.minimum = true
		case "--self":
			options.self = true
		case "--skew-second":
			options.skew = true
		case:
			append(&positional, arg)
		}
	}
	if len(positional) != 3 || (options.minimum && options.self) {
		return {}, false
	}
	options.kernel, options.disk = positional[0], positional[1]
	count, parsed := strconv.parse_int(positional[2], 10)
	if !parsed || count < 1 || count > CHECKPOINT_LIMIT {
		return {}, false
	}
	options.count = count
	return options, true
}

// The second machine: ORACLE_CONFIG, the minimum sizes with --minimum, or V1 with --self.
second_config :: proc(options: Options) -> machine.Machine_Config {
	if options.self {
		return machine.V1_CONFIG
	}
	if options.minimum {
		return machine.V2_MIN_CONFIG
	}
	return machine.ORACLE_CONFIG
}

start_pair :: proc(pair: ^Pair, options: Options) -> bool {
	image, err := os.read_entire_file(options.kernel, context.allocator)
	if err != nil {
		fmt.eprintfln("Could not read %s", options.kernel)
		return false
	}
	defer delete(image)
	pair.a, pair.b, pair.skew = frame_make(), frame_make(), options.skew
	if !machine.init(&pair.first, config = machine.V1_CONFIG) ||
	   !machine.init(&pair.second, config = second_config(options)) {
		fmt.eprintln("Could not initialize the machines")
		return false
	}
	for system in ([]^machine.Machine{&pair.first, &pair.second}) {
		if !machine.load_disk_file(system, options.disk) || !machine.load_native(system, image) {
			fmt.eprintfln("Could not load %s with %s", options.kernel, options.disk)
			return false
		}
	}
	return true
}

stop_pair :: proc(pair: ^Pair) {
	machine.destroy(&pair.first)
	machine.destroy(&pair.second)
	frame_delete(&pair.a)
	frame_delete(&pair.b)
}

// Checkpoints 1 to count, then the end word. Both machines wait in the guest while the host
// composes them, and each is answered only after the comparison.
run_checkpoints :: proc(pair: ^Pair, count: int) -> bool {
	for n in 1 ..= count {
		word := CHECKPOINT_BASE + u32(n)
		name := fmt.tprintf("%d", n)
		posted, reached := reach(pair, word, UNIFORM_FLAG, name)
		if !reached || !settle(pair, name) {
			return false
		}
		uniform_allowed := posted != word
		if !compare_checkpoint(name, &pair.first, &pair.second, &pair.a, &pair.b, uniform_allowed) {
			return false
		}
		answer(pair, posted)
	}
	if _, reached := reach(pair, CHECKPOINT_END, 0, "end"); !reached {
		return false
	}
	answer(pair, CHECKPOINT_END)
	return true
}

// Both machines post word, or both post it with the optional flag. Returns the word posted.
reach :: proc(pair: ^Pair, word, optional: u32, name: string) -> (posted: u32, ok: bool) {
	posted = wait_word(&pair.first, "v1", word, optional, name) or_return
	wait_word(&pair.second, "v2", posted, 0, name) or_return
	return posted, true
}

// Both guests now wait a frame at a time for their answer and draw nothing. Each machine runs one
// more vertical blank, so what its guest wrote last is latched, and a V2 machine runs until no
// commit is waiting and no frame is in flight: a Graphics V2 frame starts at one vertical blank
// and is published at a later one, so its picture may not be on the display when the guest posts.
settle :: proc(pair: ^Pair, name: string) -> bool {
	return settle_machine(&pair.first, "v1", name) && settle_machine(&pair.second, "v2", name)
}

settle_machine :: proc(system: ^machine.Machine, label: string, name: string) -> bool {
	for _ in 0 ..= SETTLE_LIMIT {
		result, ran := machine.run_vblanks(system, 1)
		if !ran || result.state.phase == .Halted || result.state.fault != .None {
			state := result.state
			fmt.printfln("checkpoint %s: %s stopped (%v, %v)", name, label, state.phase, state.fault)
			print_console(system, label)
			return false
		}
		if !frame_outstanding(system) {
			return true
		}
	}
	fmt.printfln(
		"checkpoint %s: %s did not publish its frame within %d vertical blanks",
		name,
		label,
		SETTLE_LIMIT,
	)
	return false
}

// Whether a Graphics V2 device has a commit validating or pending, or a frame running or complete
// and not yet published. A V1 machine never has.
frame_outstanding :: proc(system: ^machine.Machine) -> bool {
	state, is_v2 := machine.inspect_gfx2(system)
	if !is_v2 {
		return false
	}
	return state.frame_state != 0 || state.commit_state == 1 || state.commit_state == 2
}

answer :: proc(pair: ^Pair, word: u32) {
	machine.send_mail(&pair.first, word)
	machine.send_mail(&pair.second, word | (SKEW_FLAG if pair.skew else 0))
}

// Runs system a vertical blank at a time until it posts word, with or without the bits of
// optional. Any other word, a stopped CPU or VBLANK_LIMIT blanks without the word fails the
// checkpoint and prints why.
wait_word :: proc(
	system: ^machine.Machine, label: string, word, optional: u32, name: string,
) -> (
	found: u32,
	ok: bool,
) {
	for blanks in 0 ..= VBLANK_LIMIT {
		if posted, present := machine.receive_mail(system); present {
			if posted == word || posted == word | optional {
				return posted, true
			}
			fmt.printfln("checkpoint %s: %s posted %08x, not %08x", name, label, posted, word)
			print_console(system, label)
			return 0, false
		}
		if blanks == VBLANK_LIMIT {
			break
		}
		result, ran := machine.run_vblanks(system, 1)
		if !ran || result.state.phase == .Halted || result.state.fault != .None {
			state := result.state
			fmt.printfln("checkpoint %s: %s stopped (%v, %v)", name, label, state.phase, state.fault)
			print_console(system, label)
			return 0, false
		}
	}
	fmt.printfln(
		"checkpoint %s: %s did not post %08x within %d vertical blanks",
		name,
		label,
		word,
		VBLANK_LIMIT,
	)
	print_console(system, label)
	return 0, false
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
