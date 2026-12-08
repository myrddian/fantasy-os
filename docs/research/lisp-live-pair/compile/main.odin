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

measure :: proc(m: ^machine.Machine, label, form, expected: string, max_polls := 190_000) {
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
	for _ in 0 ..< max_polls {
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
	if len(os.args) == 4 && os.args[3] == "workspace" {
		measure_workspaces(&m)
		return
	}
	if len(os.args) == 4 && os.args[3] == "verify" {
		verify_definitions(&m)
		return
	}
	form := "(defun pairwalk (xs) (let ((out nil)) (dolist (x xs (reverse out)) " +
	        "(when (consp x) (setq out (cons (list (car x) (cdr x)) out))))))"
	for trial in 0 ..< 9 {
		measure(&m, fmt.tprintf("compile-%d", trial), form, "PAIRWALK")
		measure(&m, fmt.tprintf("run-%d", trial), "(pairwalk '((1 . 2) 3 (4 5)))", "((1 2) (4 (5)))")
		free_all(context.temp_allocator)
	}
}

verify_definitions :: proc(m: ^machine.Machine) {
	measure(m, "a", "(defun head (x) (car x))", "HEAD")
	measure(m, "d", "(defun tail (x) (cdr x))", "TAIL")
	measure(m, "dotted", "(list (head '(4 . 5)) (tail '(4 . 5)))", "(4 5)")
	measure(m, "nil", "(list (head nil) (tail nil))", "(NIL NIL)")
	measure(m, "type", " (handler-case (head 17) (type-error (c) 71))", "71")
	measure(m, "local", "(defun shadow (v) (flet ((car (x) x)) (car v)))", "SHADOW")
	measure(m, "local-run", "(shadow '(7 . 8))", "(7 . 8)")
	measure(m, "save", "(progn (defvar *saved-head* (function car)) 72)", "72")
	measure(m, "stage", "(defun stage () (car (progn (defun car (x) 83) (cons 1 2))))", "STAGE")
	measure(m, "new-tail", "(defun cdr (x) 84)", "CDR")
	measure(m, "rebound-tail", "(tail '(2 . 3))", "84")
	measure(m, "mutate-arg", "(stage)", "83")
	measure(m, "rebound-head", "(head '(1 2))", "83")
	measure(m, "saved", "(funcall *saved-head* '(91 . 3))", "91")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
