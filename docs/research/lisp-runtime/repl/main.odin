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

step :: proc(m: ^machine.Machine, clocks: u32) {
	_, reason := machine.run_until(m, clocks)
	assert(reason == .Budget)
}

ready :: proc(m: ^machine.Machine, expected: string) -> bool {
	x, y := machine.cursor_position(m)
	if x != 6 || y == 0 {
		return false
	}
	prompt := machine.text_row(m, y)
	defer delete(prompt)
	if prompt != "LISP>" || expected == "" {
		return prompt == "LISP>"
	}
	result := machine.text_row(m, y-1)
	defer delete(result)
	return result == expected
}

measure :: proc(m: ^machine.Machine, label, form, expected: string) {
	for i := 0; i < len(form); i += 20 {
		_, accepted := machine.type_text(m, form[i:min(i+20, len(form))])
		assert(accepted)
		step(m, 500_000)
	}
	snapshot := make([]byte, machine.snapshot_size(m))
	assert(machine.save_snapshot(m, snapshot) && machine.restore_snapshot(m, snapshot))
	delete(snapshot)
	start := machine.inspect(m).clocks
	_, accepted := machine.type_text(m, "\n")
	assert(accepted)
	for _ in 0 ..< 190_000 {
		step(m, 4_000)
		if ready(m, expected) {
			fmt.printfln("%s %d", label, machine.inspect(m).clocks-start)
			return
		}
	}
	panic("expected Lisp result and prompt did not appear")
}

main :: proc() {
	m: machine.Machine
	assert(machine.init(&m))
	defer machine.destroy(&m)
	kernel, err := os.read_entire_file("build/kernel.c32n", context.allocator)
	assert(err == nil && machine.load_native(&m, kernel) && machine.load_disk_file(&m, os.args[1]))
	delete(kernel)
	bits, read_error := os.read_entire_file(os.args[2], context.allocator)
	assert(read_error == nil)
	defer delete(bits)
	firmware, valid := microcode.read_image(bits)
	assert(valid && machine.load_program(&m, &firmware))
	step(&m, 48_000_000)
	assert(machine.hotspot_start(&m, 4_000))
	measure(&m, "startup", "run lisp", "")
	measure(&m, "scalar", "(+ 20 22)", "42")
	measure(&m, "def-sum", "(defun accum (n) (let ((s 0)) (dotimes (i n s) (setq s (+ s i)))))", "ACCUM")
	measure(&m, "sum", "(accum 300)", "44850")
	interpreted := "(let ((s 0)) (dotimes (i 300 s) (setq s (+ s i))))"
	measure(&m, "interpreted", interpreted, "44850")
	measure(&m, "def-list", "(defun pairs (n) (let ((a nil)) (dotimes (i n (length a)) (setq a (cons i a)))))", "PAIRS")
	measure(&m, "pairs", "(pairs 300)", "300")
	measure(&m, "def-hop", "(defun hop (v) (+ v 3))", "HOP")
	measure(&m, "def-calls", "(defun hops (n) (let ((s 0)) (dotimes (i n s) (setq s (hop s)))))", "HOPS")
	measure(&m, "calls", "(hops 300)", "900")
	measure(&m, "def-bulk", "(defun bulk (a b) (copy-string-range b 0 a 0 (length a)) (length b))", "BULK")
	measure(&m, "def-data", "(progn (defvar *a* (make-string 4096)) (defvar *b* (make-string 4096)) 73)", "73")
	step(&m, 160_000_000)
	base := make([]byte, machine.snapshot_size(&m))
	defer delete(base)
	assert(machine.save_snapshot(&m, base))
	trials := [?]struct {label, form, expected: string} {
		{"sum", "(accum 300)", "44850"},
		{"pairs", "(pairs 300)", "300"},
		{"calls", "(hops 300)", "900"},
		{"interpreted", interpreted, "44850"},
		{"bulk", "(bulk *a* *b*)", "4096"},
		{"interpreted-pairs", "(let ((a nil)) (dotimes (i 300 (length a)) (setq a (cons i a))))", "300"},
		{"multi-setq", "(let ((s 0) (v 0)) (dotimes (i 300 v) (setq s (+ s i) v s)))", "44850"},
	}
	for trial in trials {
		assert(machine.restore_snapshot(&m, base))
		for i in 0..<30 {
			measure(&m, fmt.tprintf("warm-%s-%d", trial.label, i), trial.form, trial.expected)
			free_all(context.temp_allocator)
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
