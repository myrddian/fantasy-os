/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package main

import "core:fmt"
import "core:strings"
import "cons32:simulator/machine"

check_pilot :: proc(g: ^Game, text: string) {
	send(g, "e")
	wait_glyph(g, 9, "LISP SOURCE EDITOR")
	send(g, "\x01")
	for i := 0; i < len(text); i += 12 {
		send(g, text[i:min(i+12, len(text))])
		machine.run_until(&g.m, 5_000_000)
	}
	machine.push_key(&g.m, 59, true)
	machine.push_key(&g.m, 59, false)
	stop_at(g, g.control)
	assert(strings.contains(row(g, 5, 47, 118), "compiled"))
	send(g, "n")
	stop_at(g, g.control)
	fmt.printfln("verify action %s / %s", row(g, 90, 32, 32), row(g, 5, 47, 118))
	assert(strings.contains(row(g, 90, 32, 32), "WAIT"))
}

verify_readers :: proc(g: ^Game) {
	valid := "(defun bot () " +
	         "(let ((v (make-byte-vector 6))) (%byte-set v 5 239) " +
	         "(if (and (= (aref #(17 31) 1) 31) (= (byte-ref v 5) 239) " +
	         "(handler-case (aref #(1) -1) (error (c) t)) " +
	         "(handler-case (byte-ref v 6) (error (c) t)) " +
	         "(handler-case (byte-ref 17 0) (type-error (c) t)) " +
	         "(flet ((aref (x y) :shadow)) (eq (aref 7 3) :shadow))) :wait :back)))"
	check_pilot(g, valid)
	override := "(defun read-pilot (v) (byte-ref v 0))\n" +
	            "(defun bot () (let ((v (make-byte-vector 1))) " +
	            "(if (and (= (read-pilot v) 0) " +
	            "(= (byte-ref (progn (defun byte-ref (x i) 1) v) 0) 1) " +
	            "(= (read-pilot v) 1)) :wait :back)))"
	check_pilot(g, override)
	fmt.println("verified vector and byte reads, fallback, lexical and live binding")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
