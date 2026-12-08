/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package main

import "core:fmt"
import "core:os"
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
	install_control_store(&m, os.args[2])
	step(&m, 48_000_000)
	assert(machine.hotspot_start(&m, 4_000))
	measure(&m, "startup", "run lisp", "")
	measure(&m, "build-loop",
	        "(defun predicate-run (n) (let ((sum 0)) (dotimes (i n sum) " +
	        "(setq sum (+ sum (if (< i 50) (if (eq i i) 1 0) 2))))))", "PREDICATE-RUN")
	for i in 0 ..< 60 {
		measure(&m, fmt.tprintf("loop-%d", i), "(predicate-run 100)", "150")
		free_all(context.temp_allocator)
	}
	measure(&m, "define-lt", "(defun choose-lt (x y) (if (< x y) 11 22))", "CHOOSE-LT")
	measure(&m, "signed", "(list (choose-lt -536870912 536870911) (choose-lt -1 -2) (choose-lt 0 0))", "(11 22 22)")
	measure(&m, "wrong-type", "(handler-case (choose-lt 'a 2) (type-error (c) 77))", "77")
	measure(&m, "define-eq", "(defun choose-eq (x y) (if (eq x y) 11 22))", "CHOOSE-EQ")
	measure(&m, "identity", "(let ((x (list 1))) (list (choose-eq x x) (choose-eq x (list 1))))", "(11 22)")
	measure(&m, "define-local", "(defun local-test () (flet ((< (x y) 'yes)) (if (< 2 1) 31 32)))", "LOCAL-TEST")
	measure(&m, "local", "(local-test)", "31")
	measure(&m, "define-values", "(defun result-values (a b) (if (eq a b) (values 1 2) (values 3 4)))", "RESULT-VALUES")
	measure(&m, "values", "(multiple-value-list (result-values 1 1))", "(1 2)")
	measure(&m, "define-same", "(defun replace-eq () (if (eq 'a (progn (defun eq (a b) 'new) 'b)) 11 22))", "REPLACE-EQ")
	measure(&m, "status", "(defvar *effects* 0)", "*EFFECTS*")
	measure(&m, "define-rebind",
	        "(defun new-test () (if (< (progn (setq *effects* (1+ *effects*)) 9) " +
	        "(progn (setq *effects* (* 10 *effects*)) (defun < (a b) 'yes) 1)) 11 22))", "NEW-TEST")
	measure(&m, "live", "(list (new-test) *effects* (choose-lt 5 1) (replace-eq) (choose-eq 1 2))", "(11 10 11 11 11)")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
