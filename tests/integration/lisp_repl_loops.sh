#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Loops typed at the native REPL: a DOTIMES or DOLIST with nothing in it that needs the compiler
# is interpreted in place of its compiled form. Each case expects what the compiled loop gave
# before the stand-in existed: values, output, error text and restarts. The logical frames of a
# stand-in error show the interpreter's EVAL frames instead of the compiled entries.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-repl-loops","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000
. "$(dirname "$0")/kernel/session.sh"

# form TEXT [CLOCKS...]: types TEXT in pieces that fit the input FIFO, then Enter, runs each
# budget in turn (by default STEP_CLOCKS) and reads the screen.
form() {
    text=$1
    shift
    printf '%s\n' "$text" | fold -w 24 >"$scratch/form.txt"
    while IFS= read -r piece; do
        encoded=$(printf '%s\n' "$piece" | jq -Rr @json)
        encoded=${encoded#\"}
        keys "${encoded%\"}"
        clocks 1000000
    done <"$scratch/form.txt"
    keys '\n'
    if [ "$#" -eq 0 ]; then
        set -- "$STEP_CLOCKS"
    fi
    for budget in "$@"; do
        clocks "$budget"
    done
    screen
}

start loops
keys 'run lisp\n'
# The native REPL takes about 250M edges to load its prelude and cached compiler.
for budget in 1 2 3 4 5 6 7; do
    clocks 50000000
done
screen
form '(dotimes (i 5 i))'
form '(let ((a nil)) (dotimes (i 4 a) (setq a (cons i a))))'
form "(dolist (x '(1 2 3) 'done) (format t \"~d~%\" x))"
form '(dolist (x (list 1 2 3) x))'
form '(let ((n 0)) (dotimes (i (setq n (+ n 2)) n)))'
form '(let ((s 0)) (dotimes (i 3 s) (dotimes (j 3) (setq s (+ s (* i j))))))'
form '(multiple-value-list (dotimes (i 2 (values 1 2))))'
form '(dotimes (i 3 i) (unless (= i 1) (format t "~d~%" i)))'
form '(defvar *k* 100)'
form '(defparameter *trace* nil)'
form '(dotimes (*k* 3 *trace*) (setq *trace* (cons *k* *trace*)))'
form '*k*'
form '(dotimes (i "a"))'
form 'ABORT'
form "(dolist (x '(1 . 2)))"
form 'ABORT'
form '(let ((a 0)) (dotimes (i 2 a) (setq a (+ a (car 5)))))'
form 'USE-VALUE (7)'
form 'USE-VALUE (8)'
form '(dotimes (i 2) (error "boom ~d" i))'
form 'ABORT'
form '(dotimes (i 10) (when (= i 3) (return i)))' 50000000 50000000
# Exercise the interpreter's staged operands through the ordinary native REPL.
form '(multiple-value-list (+ (values 7 99) (values 4 5)))'
form '(list (+) (+ 1) (+ 1 2 3) (+ 1 2 3 4))'
form '(car (cons (list 17) (progn (%yield) nil)))'
form '(defvar *v* (make-byte-vector 1))'
form '(byte-ref *v* 0)'
form '(defvar *old* (function byte-ref))'
form "(defun swap () (eval '(defun byte-ref (a b) (list a b))))" 50000000 50000000
form '(byte-ref (setq *k* (1+ *k*)) (progn (swap) *k*))' 50000000 50000000
form '(funcall *old* *v* 0)'
# A yielding RHS mutates the source name. The original binding still receives its primary value.
form "(defvar *src* '(setq *k* (progn (%yield) (rplaca (cdr *src*) :bad) (values 19 20))))"
form '(multiple-value-list (eval *src*))'
form '*k*'
form '(setq)'
form '(let ((x 1) (y 2)) (setq x y y (+ x 3)) (list x y))'
form '(setq *k* (setq *k* 77) :bad 2)'
form 'ABORT'
form '(setq *k* (setq *k* 77) . 3)'
form 'ABORT'
form '(setq :bad (setq *k* 77))'
form 'ABORT'
form "(defvar *loop* (list 'setq '*k* 77))"
form '(progn (rplacd (cdr (cdr *loop*)) (cdr *loop*)) (eval *loop*))'
form 'ABORT'
form '*k*'
form ':quit'
finish

expect_lines 1 '/> run lisp' 'LISP>' 'Starting native Lisp...' 'CONS-32 Lisp native REPL. Type :quit to leave.'
expect_lines 2 'LISP> (dotimes (i 5 i))' 'LISP>' '5'
expect_lines 3 'LISP> (let ((a nil)) (dotimes (i 4 a) (setq a (cons i a))))' 'LISP>' '(3 2 1 0)'
expect_lines 4 "LISP> (dolist (x '(1 2 3) 'done) (format t \"~d~%\" x))" 'LISP>' 1 2 3 DONE
expect_lines 5 'LISP> (dolist (x (list 1 2 3) x))' 'LISP>' 'NIL'
expect_lines 6 'LISP> (let ((n 0)) (dotimes (i (setq n (+ n 2)) n)))' 'LISP>' '2'
expect_lines 7 'LISP> (let ((s 0)) (dotimes (i 3 s) (dotimes (j 3) (setq s (+ s (* i j))))))' 'LISP>' '9'
expect_lines 8 'LISP> (multiple-value-list (dotimes (i 2 (values 1 2))))' 'LISP>' '(1 2)'
expect_lines 9 'LISP> (dotimes (i 3 i) (unless (= i 1) (format t "~d~%" i)))' 'LISP>' 0 2 3
expect_lines 12 'LISP> (dotimes (*k* 3 *trace*) (setq *trace* (cons *k* *trace*)))' 'LISP>' '(2 1 0)'
expect_lines 13 'LISP> *k*' 'LISP>' '100'
expect_lines 14 'LISP> (dotimes (i "a"))' 'DEBUG>' 'Error: type-error: expected a fixnum' \
    'Logical frames:' '  #0 SIGNAL' '  #1 EVAL' 'Restarts: ABORT'
expect_lines 15 'DEBUG> ABORT' 'LISP>'
expect_lines 16 "LISP> (dolist (x '(1 . 2)))" 'DEBUG>' 'Error: type-error: DOLIST requires a proper list' \
    'Logical frames:' '  #0 SIGNAL' '  #1 EVAL' 'Restarts: ABORT'
expect_lines 17 'DEBUG> ABORT' 'LISP>'
expect 18 'LISP> (let ((a 0)) (dotimes (i 2 a) (setq a (+ a (car 5)))))' '
    .[0] == "Error: type-error: expected a cons or NIL" and
    any(.[]; . == "Restarts: ABORT USE-VALUE") and all(.[]; test("NATIVE") | not)
'
expect 19 'DEBUG> USE-VALUE (7)' '.[0] == "Error: type-error: expected a cons or NIL"'
expect_lines 20 'DEBUG> USE-VALUE (8)' 'LISP>' '15'
expect_lines 21 'LISP> (dotimes (i 2) (error "boom ~d" i))' 'DEBUG>' 'Error: boom 0' \
    'Logical frames:' '  #0 SIGNAL' '  #1 EVAL' 'Restarts: ABORT'
expect_lines 22 'DEBUG> ABORT' 'LISP>'
expect_lines 23 'LISP> (dotimes (i 10) (when (= i 3) (return i)))' 'LISP>' '3'
expect_lines 24 'LISP> (multiple-value-list (+ (values 7 99) (values 4 5)))' 'LISP>' '(11)'
expect_lines 25 'LISP> (list (+) (+ 1) (+ 1 2 3) (+ 1 2 3 4))' 'LISP>' '(0 1 6 10)'
expect_lines 26 'LISP> (car (cons (list 17) (progn (%yield) nil)))' 'LISP>' '(17)'
expect_lines 28 'LISP> (byte-ref *v* 0)' 'LISP>' '0'
expect_lines 31 'LISP> (byte-ref (setq *k* (1+ *k*)) (progn (swap) *k*))' 'LISP>' '(101 101)'
expect_lines 32 'LISP> (funcall *old* *v* 0)' 'LISP>' '0'
expect_lines 34 'LISP> (multiple-value-list (eval *src*))' 'LISP>' '(19)'
expect_lines 35 'LISP> *k*' 'LISP>' '19'
expect_lines 36 'LISP> (setq)' 'LISP>' 'NIL'
expect_lines 37 'LISP> (let ((x 1) (y 2)) (setq x y y (+ x 3)) (list x y))' 'LISP>' '(2 5)'
expect 38 'LISP> (setq *k* (setq *k* 77) :bad 2)' '.[0] == "Error: program-error: malformed SETQ"'
expect 40 'LISP> (setq *k* (setq *k* 77) . 3)' '.[0] == "Error: program-error: malformed SETQ"'
expect 42 'LISP> (setq :bad (setq *k* 77))' '.[0] == "Error: program-error: malformed SETQ"'
expect 45 'LISP> (progn (rplacd (cdr (cdr *loop*)) (cdr *loop*)) (eval *loop*))' \
    '.[0] == "Error: program-error: malformed SETQ"'
expect_lines 47 'LISP> *k*' 'LISP>' '19'
expect_lines 48 'LISP> :quit' '/>' 'exit 0'
echo 'Lisp REPL loops: interpreted DOTIMES and DOLIST match the compiled results'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
