/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package main

import "core:fmt"
import "cons32:simulator/machine"

measure_workspaces :: proc(m: ^machine.Machine) {
	cases := [?]struct {label, form, name, call, result: string, repeats: int} {
		{
			"pair",
			"(defun pairwalk (xs) (let ((out nil)) (dolist (x xs (reverse out)) " +
			"(when (consp x) (setq out (cons (list (car x) (cdr x)) out))))))",
			"PAIRWALK", "(pairwalk '((1 . 2) 3 (4 5)))", "((1 2) (4 (5)))", 9,
		},
		{
			"flet", "(defun inner (x) (flet ((car (q) (+ q 7))) (car x)))",
			"INNER", "(inner 2)", "9", 9,
		},
		{
			"library", ":compile /LISP/CONDITIONS.LSP", "LISP> :compile /LISP/CONDITIONS.LSP",
			"(handler-case (car 5) (type-error (c) 71))", "71", 5,
		},
		{
			"prelude", ":compile /LISP/PRELUDE.LSP", "LISP> :compile /LISP/PRELUDE.LSP",
			"(let ((x 8)) (incf x 3))", "11", 3,
		},
		{"tiny", "(defun bump (x) (1+ x))", "BUMP", "(bump 41)", "42", 9},
		{
			"sum", "(defun accum (n) (let ((s 0)) (dotimes (i n s) (setq s (+ s i)))))",
			"ACCUM", "(accum 300)", "44850", 9,
		},
	}
	snapshot := make([]byte, machine.snapshot_size(m))
	defer delete(snapshot)
	assert(machine.save_snapshot(m, snapshot))
	for item in cases {
		assert(machine.restore_snapshot(m, snapshot))
		for trial in 0..<item.repeats {
			measure(m, fmt.tprintf("%s-%d", item.label, trial), item.form, item.name, 500_000)
			free_all(context.temp_allocator)
			measure(m, "check", item.call, item.result)
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
