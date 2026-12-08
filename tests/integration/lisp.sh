#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: lisp.sh MCP KERNEL.c32n SYSTEM-IMG [bootstrap|runtime]
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000
. "$(dirname "$0")/kernel/session.sh"

edit_wrapped_input() {
    # The prompt occupies six columns. Put 1 in the last column, then replace it.
    # Split the spaces to fit the input FIFO and let the guest drain each batch.
    keys "$(printf '%30s' '')"
    clocks "$STEP_CLOCKS"
    keys "$(printf '%30s' '')"
    clocks "$STEP_CLOCKS"
    keys "$(printf '%13s' '')1"
    clocks "$STEP_CLOCKS"
    cmd "$1$2"
}

test_bootstrap() {
    start lisp
    keys 'run lisp --no-debugger --seed\n'
    clocks 50000000
    clocks 50000000
    clocks 20000000
    screen
    cmd "'(a . b)"
    cmd '(car nil)'
    keys '(funcall ((lambda (x) '
    clocks "$STEP_CLOCKS"
    keys '(lambda (y) (+ x y))) 40) 2)\n'
    clocks "$STEP_CLOCKS"
    screen
    cmd '(let ((x 5)) (* x -3))'
    cmd '(if nil (/ 1 0) 8)'
    cmd '-536870912'
    cmd '(+ 536870911 1)'
    cmd '(car 5)'
    cmd '(/ 1 0)'
    cmd '(a . b c)'
    cmd '(cons 4 2)'
    edit_wrapped_input '\b' 2
    edit_wrapped_input '\u007f' 3
    cmd ':quit'
    finish

    expect_lines 1 '/> run lisp --no-debugger --seed' 'LISP>' 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.'
    expect_lines 2 "LISP> '(a . b)" 'LISP>' '(A . B)'
    expect_lines 3 'LISP> (car nil)' 'LISP>' 'NIL'
    expect_lines 4 'LISP> (funcall ((lambda (x) (lambda (y) (+ x y))) 40) 2)' 'LISP>' '42'
    expect_lines 5 'LISP> (let ((x 5)) (* x -3))' 'LISP>' '-15'
    expect_lines 6 'LISP> (if nil (/ 1 0) 8)' 'LISP>' '8'
    expect_lines 7 'LISP> -536870912' 'LISP>' '-536870912'
    expect_lines 8 'LISP> (+ 536870911 1)' 'LISP>' 'Error: fixnum-overflow'
    expect_lines 9 'LISP> (car 5)' 'LISP>' 'Error: type-error: expected a cons or NIL'
    expect_lines 10 'LISP> (/ 1 0)' 'LISP>' 'Error: division-by-zero'
    expect_lines 11 'LISP> (a . b c)' 'LISP>' 'Error: reader-error: expected closing parenthesis'
    expect_lines 12 'LISP> (cons 4 2)' 'LISP>' '(4 . 2)'
    expect_lines 13 "$(printf 'LISP>%74s2' '')" 'LISP>' '' '2'
    expect_lines 14 "$(printf 'LISP>%74s3' '')" 'LISP>' '' '3'
    expect_lines 15 'LISP> :quit' '/>' 'exit 0'

    start pool
    keys 'run /BIN/TST/LISPPOOL\n'
    clocks 50000000
    clocks 45000000
    clocks 25000000
    screen
    cmd ':quit'
    finish

    expect_lines 1 'LISP>' 'Lisp pool has 288 arena pages and 20 metadata pages.'
    expect_lines 2 ':quit' '/>' 'Lisp pool returned to baseline.' 'exit 0'
    STEP_CLOCKS=20000000
    start seed
    keys 'run lisp --no-debugger '
    clocks 1000000
    keys '--seed /LISP/SEED.LSP\n'
    clocks 50000000
    clocks 50000000
    clocks 20000000
    screen
    cmd "(seed-probe '(+ 3 4))"
    keys "(seed-probe '(+ 3 4) 7 "
    clocks "$STEP_CLOCKS"
    keys ':limit 12)\n'
    clocks "$STEP_CLOCKS"
    screen
    keys "(seed-probe '(+ 3 4) 7 "
    clocks "$STEP_CLOCKS"
    keys ':unknown 12)\n'
    clocks "$STEP_CLOCKS"
    screen
    cmd "(funcall #'seed-order 38)"
    keys '(let ((*seed-bias* 8)) '
    clocks "$STEP_CLOCKS"
    keys "(seed-probe '(+ 3 4)))\\n"
    clocks "$STEP_CLOCKS"
    screen
    cmd '(let ((*seed-bias* 8)) (/ 1 0))'
    cmd '(seed-probe 4)'
    cmd ':load /LISP/SEED.LSP' 6000000
    cmd '(seed-order 38)'
    cmd ':quit'
    keys 'run /BIN/TST/LISPSEED\n'
    clocks 50000000
    clocks 50000000
    screen
    finish

    expect_lines 1 '/> run lisp --no-debugger --seed /LISP/SEED.LSP' 'LISP>' 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.'
    expect_lines 2 "LISP> (seed-probe '(+ 3 4))" 'LISP>' '(1 5 3 NIL 0 NIL)'
    expect_lines 3 "LISP> (seed-probe '(+ 3 4) 7 :limit 12)" 'LISP>' '(1 5 10 T 2 T)'
    expect_lines 4 "LISP> (seed-probe '(+ 3 4) 7 :unknown 12)" 'LISP>' 'Error: program-error: unknown keyword argument'
    expect_lines 5 "LISP> (funcall #'seed-order 38)" 'LISP>' '42'
    expect_lines 6 "LISP> (let ((*seed-bias* 8)) (seed-probe '(+ 3 4)))" 'LISP>' '(1 5 11 NIL 0 NIL)'
    expect_lines 7 'LISP> (let ((*seed-bias* 8)) (/ 1 0))' 'LISP>' 'Error: division-by-zero'
    expect_lines 8 'LISP> (seed-probe 4)' 'LISP>' '(1 4 4 NIL 0 NIL)'
    expect_lines 10 'LISP> (seed-order 38)' 'LISP>' '42'
    expect_lines 11 'LISP> :quit' '/>' 'exit 0'
    expect_lines 12 '/> run /BIN/TST/LISPSEED' '/>' 'Lisp seed tags, roots and failed allocations passed.' 'exit 0'
    echo 'Lisp bootstrap: REPL, lexical evaluation, seed loading and arena reclamation passed'
}

test_runtime() {
    STEP_CLOCKS=20000000
    start idle
    keys 'run lisp --seed\n'
    clocks 50000000
    clocks 50000000
    clocks 20000000
    screen
    cmd '(defparameter *progress* 0)'
    keys '(%spawn (lambda ()'
    clocks "$STEP_CLOCKS"
    keys ' (%sleep 700)'
    clocks "$STEP_CLOCKS"
    keys ' (setq *progress* 42)))\n'
    clocks "$STEP_CLOCKS"
    screen
    clocks 50000000
    cmd '*progress*'
    cmd '(%join 1)'
    cmd ':quit'
    finish

    expect_lines 2 'LISP> (defparameter *progress* 0)' 'LISP>' '*PROGRESS*'
    expect_lines 3 'LISP> (%spawn (lambda () (%sleep 700) (setq *progress* 42)))' 'LISP>' '1'
    expect_lines 4 'LISP> *progress*' 'LISP>' '42'
    expect_lines 5 'LISP> (%join 1)' 'LISP>' '42'
    expect_lines 6 'LISP> :quit' '/>' 'exit 0'

    start processes
    cmd 'run /BIN/TST/LISPPROC' 50000000
    clocks 50000000
    clocks 50000000
    clocks 50000000
    clocks 50000000
    clocks 50000000
    clocks 50000000
    clocks 50000000
    clocks 50000000
    screen
    finish

    expect_lines 2 '/> run /BIN/TST/LISPPROC' '/>' 'Lisp logical frames, worker isolation and native dispatch passed.' 'exit 0'
    start collection
    cmd 'run /BIN/TST/LISPGC' 50000000
    clocks 50000000
    screen
    finish

    expect_lines 2 'Lisp collector reclaimed cycles and preserved live roots.' '/>' 'exit 0'
    jq -er 'select(.id == 1002) | .result.structuredContent.lines[] |
        select(startswith("Lisp GC "))' "$out"

    start dense_collection
    cmd 'run /BIN/TST/LISPGCEDGE' 50000000
    clocks 50000000
    screen
    finish
    expect_lines 2 'Lisp collector bounded fresh header bursts.' '/>' 'exit 0'
    jq -er 'select(.id == 1002) | .result.structuredContent.lines[] |
        select(startswith("Lisp GC "))' "$out"

    start option
    # Loading LISP, with LIBGFX linked in, takes about 105 million clocks.
    keys 'run lisp --pair-pages 0\n'
    clocks 50000000
    clocks 50000000
    clocks 30000000
    screen
    keys 'run lisp --pair-pages 4 --seed\n'
    clocks 50000000
    clocks 50000000
    clocks 50000000
    screen
    cmd '(+ 1 2)'
    cmd ':quit'
    finish
    expect_lines 1 '/> run lisp --pair-pages 0' '/>' 'LISP: --pair-pages needs 1 to 1024 pages' 'exit 1'
    expect_lines 2 '/> run lisp --pair-pages 4 --seed' 'LISP>' 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.'
    expect_lines 3 'LISP> (+ 1 2)' 'LISP>' '3'
    expect_lines 4 'LISP> :quit' '/>' 'exit 0'
    echo 'Lisp runtime: processes, roots, collection and arena options passed'
}

case ${4-all} in
    bootstrap) test_bootstrap ;;
    runtime) test_runtime ;;
    all) test_bootstrap; test_runtime ;;
    *) fail "unknown Lisp test group '$4'" ;;
esac

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
