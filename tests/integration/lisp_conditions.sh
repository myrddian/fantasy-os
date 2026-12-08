#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Exercise logical conditions and the real guarded guest DIV in the standard REPL.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-conditions","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=14000000
# The native guard decodes the loaded Lisp text up to the fault and recovery entries.
NATIVE_DIVIDE_CLOCKS=32000000
. "$(dirname "$0")/kernel/session.sh"

type_form() {
    printf '%s\n' "$1" | fold -w 24 > "$scratch/form.txt"
    while IFS= read -r piece; do
        encoded=$(printf '%s\n' "$piece" | jq -Rr @json)
        encoded=${encoded#\"}
        keys "${encoded%\"}"
        clocks 1000000
    done < "$scratch/form.txt"
    cmd '' "${2:-25000000}"
}

start debugger
keys 'run lisp --seed\n'
clocks 50000000
clocks 40000000
clocks 30000000
screen
call task_list
cmd '(car 5)'
cmd 'USE-VALUE (42)'
cmd '(/ 84 0)'
cmd 'USE-VALUE 2'
cmd '(%native-divide 84 0)' "$NATIVE_DIVIDE_CLOCKS"
call task_list
call crash_report
cmd 'USE-VALUE 2' "$NATIVE_DIVIDE_CLOCKS"
cmd '(/ 1 0)'
cmd 'ABORT'
cmd '(+ 19 23)'
cmd '(defparameter *restored* 7)'
type_form '(let ((*restored* 9)) (%control-protect (lambda () (%native-divide 84 0)) (lambda () (format t "cleanup saw ~d~%" *restored*))))' \
    "$NATIVE_DIVIDE_CLOCKS"
cmd 'ABORT'
cmd '*restored*'
cmd ':quit'
finish

expect_lines 1 '/> run lisp --seed' 'LISP>' 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.'
expect_lines 2 'LISP> (car 5)' 'DEBUG>' 'Error: type-error: expected a cons or NIL' \
    'Logical frames:' '  #0 SIGNAL' '  #1 APPLY CAR' 'Restarts: ABORT USE-VALUE'
expect_lines 3 'DEBUG> USE-VALUE (42)' 'LISP>' '42'
expect_lines 4 'LISP> (/ 84 0)' 'DEBUG>' 'Error: division-by-zero' \
    'Logical frames:' '  #0 SIGNAL' '  #1 APPLY /' 'Restarts: ABORT USE-VALUE'
expect_lines 5 'DEBUG> USE-VALUE 2' 'LISP>' '42'
expect 6 'LISP> (%native-divide 84 0)' '
    .[0] | test("^Native divide recovered in task [0-9]+ at [0-9a-f]{8} \\(reason 9\\)\\.$")
'
expect 6 'LISP> (%native-divide 84 0)' '
    .[1:7] == ["Error: division-by-zero", "Logical frames:", "  #0 SIGNAL",
               "  #1 APPLY %NATIVE-DIVIDE", "Restarts: ABORT USE-VALUE", "DEBUG>"]
'
expect_lines 7 'DEBUG> USE-VALUE 2' 'LISP>' '42'
expect_lines 9 'DEBUG> ABORT' 'LISP>'
expect_lines 10 'LISP> (+ 19 23)' 'LISP>' '42'
expect 12 '(lambda () (format t "cleanup saw ~d~%" *restored*))))' '
    any(.[]; test("^Native divide recovered in task [0-9]+")) and
    any(.[]; . == "  #1 APPLY %NATIVE-DIVIDE") and any(.[]; . == "DEBUG>")
'
expect_lines 13 'DEBUG> ABORT' 'LISP>' 'cleanup saw 9'
expect_lines 14 'LISP> *restored*' 'LISP>' '7'
expect_lines 15 'LISP> :quit' '/>' 'exit 0'
jq -e -s '
    def lisp($id): [.[] | select(.id == $id) | .result.structuredContent.tasks[] |
                    select(.name == "LISP") | .id];
    lisp(2001) as $before |
    ($before | length) == 1 and lisp(2002) == $before and
    any(.[]; .id == 2003 and .result.structuredContent.kernel == true and
        .result.structuredContent.crash == null)
' "$out" > /dev/null || fail 'guarded divide changed the Lisp task or published a fatal crash'

expect_end() {
    jq -e -s --argjson id "$((1000 + $1))" --arg value "$2" '
        any(.[]; .id == $id and
            ([.result.structuredContent.lines[] | select(. != "")][-2:] == [$value, "LISP>"]))
    ' "$out" >/dev/null || fail "step $1 did not end at the prompt with $2: $(jq -cs --argjson id "$((1000 + $1))" '.[] | select(.id == $id) | .result.structuredContent.lines' "$out")"
}

start conditions
keys 'run lisp --seed\n'
clocks 50000000
clocks 40000000
clocks 30000000
type_form '(handler-case (/ 1 0) (arithmetic-error (c) (condition-kind c)))'
type_form '(restart-case (error "retry") (pick (x) x))'
cmd 'PICK (42)'
type_form "(handler-bind ((warning (lambda (c) (invoke-restart 'muffle-warning)))) (warn \"hide\") 43)"
type_form '(format nil "~a ~s ~d ~x ~~" "a" "b" 10 15)'
type_form '(defparameter *cleanup* nil)'
type_form '(handler-case (%control-protect (lambda () (car 5)) (lambda () (setq *cleanup* (list :cleanup)))) (type-error (c) (cons :handler *cleanup*)))'
type_form "(restart-case (%control-protect (lambda () (invoke-restart 'first)) (lambda () (invoke-restart 'second))) (first () 1) (second () 2))"
type_form "(multiple-value-list (restart-case (invoke-restart 'choose 42) (choose (x) (values x (1+ x)))))"
type_form '(read "(a . b)")'
type_form '(progn (%spawn (lambda () (%sleep 300) (format t "reader worker~%"))) (read))'
cmd '42'
type_form '(restart-case (error "retry") (use-value (x) x))'
cmd 'USE-VALUE (42)'
type_form '(restart-case (restart-case (error "retry") (abort () 42)) (abort () 17))'
cmd 'ABORT' 25000000
type_form '(restart-case (error "escaped name") (|Mixed| () 42))'
cmd '|Mixed|'
type_form '(restart-case (error "name with space") (|Pick Me| (x) x))'
cmd '42 (17)'
cmd '|Pick Me| (17) (18)'
cmd '|Pick Me| (17 . 18)'
cmd '|Pick Me| (42) ; choice'
cmd ':quit'
keys 'run /BIN/TST/LISPFIX\n'
clocks 50000000
clocks 40000000
clocks 30000000
screen
finish

expect_end 1 'DIVISION-BY-ZERO'
expect 2 'LISP> (restart-case (error "retry") (pick (x) x))' '
    any(.[]; . == "Restarts: ABORT PICK") and any(.[]; . == "DEBUG>")
'
expect_lines 3 'DEBUG> PICK (42)' 'LISP>' '42'
expect_end 4 '43'
expect_end 5 '"a \"b\" 10 F ~"'
expect_end 6 '*CLEANUP*'
expect_end 7 '(:HANDLER :CLEANUP)'
expect_end 8 '2'
expect_end 9 '(42 43)'
expect_end 10 '(A . B)'
jq -e -s '
    any(.[]; .id == 1011 and
        any(.result.structuredContent.lines[]; startswith("reader worker")))
' "$out" > /dev/null || fail 'reader did not let a waiting worker run'
expect_end 12 '42'
expect 13 'LISP> (restart-case (error "retry") (use-value (x) x))' '
    any(.[]; . == "Restarts: ABORT USE-VALUE") and any(.[]; . == "DEBUG>")
'
expect_lines 14 'DEBUG> USE-VALUE (42)' 'LISP>' '42'
expect_lines 16 'DEBUG> ABORT' 'LISP>' '42'
expect 15 'LISP> (restart-case (restart-case (error "retry") (abort () 42)) (abort () 17))' '
    any(.[]; . == "Restarts: ABORT") and any(.[]; . == "DEBUG>")
'
expect 17 'LISP> (restart-case (error "escaped name") (|Mixed| () 42))' '
    any(.[]; . == "Restarts: ABORT |Mixed|") and any(.[]; . == "DEBUG>")
'
expect_lines 18 'DEBUG> |Mixed|' 'LISP>' '42'
expect 19 'LISP> (restart-case (error "name with space") (|Pick Me| (x) x))' '
    any(.[]; . == "Restarts: ABORT |Pick Me|") and any(.[]; . == "DEBUG>")
'
invalid_choice='Enter a restart name and optional argument list. USE-VALUE takes one datum.'
expect_lines 20 'DEBUG> 42 (17)' 'DEBUG>' "$invalid_choice"
expect_lines 21 'DEBUG> |Pick Me| (17) (18)' 'DEBUG>' "$invalid_choice"
expect_lines 22 'DEBUG> |Pick Me| (17 . 18)' 'DEBUG>' "$invalid_choice"
expect_lines 23 'DEBUG> |Pick Me| (42) ; choice' 'LISP>' '42'
expect_lines 25 '/> run /BIN/TST/LISPFIX' '/>' 'Lisp fixed-point boundaries and sine samples passed.' 'exit 0'
echo 'Lisp conditions: checked errors, named restarts, real divide recovery and fixed-point passed'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
