#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: lisp_compiler.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG [MODE [REBUILD-DISK]]
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
mode=${5:-rebuild}
rebuild_disk=${6:-}
directory=$(dirname "$0")
scratch=$(mktemp -d)
pid=
profile=0
b1_clock=0
trap 'test -z "$pid" || kill "$pid" 2>/dev/null || :; rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "lisp compiler: $*" >&2
    exit 1
}

request() {
    id=$((id + 1))
    printf '{"jsonrpc":"2.0","id":%s,"method":"%s","params":%s}\n' "$id" "$1" "$2" >&3
    IFS= read -r response <&4 || fail "MCP closed during $1"
    if ! printf '%s\n' "$response" | jq -e '.error == null and (.result.isError // false) == false' >/dev/null; then
        fail "$response"
    fi
}

tool() {
    request tools/call "{\"name\":\"$1\",\"arguments\":${2:-"{}"}}"
}

run() {
    tool run_until "{\"clocks\":$1}"
    clocks=$(printf '%s\n' "$response" | jq -re '.result.structuredContent.state.clocks')
}

read_console() {
    tool console_read
    screen=$(printf '%s\n' "$response" | jq -r '.result.structuredContent.lines[] | select(length > 0)')
    last=$(printf '%s\n' "$screen" | tail -n 1)
}

type_text() {
    typed=$1
    chunks=$(jq -cn --arg text "$typed" '
        range(0; ($text | length); 24) as $i | {text: $text[$i:$i+24]}')
    while IFS= read -r chunk; do
        if [ -n "$chunk" ]; then
            tool console_type "$chunk"
            run 1000000
        fi
    done <<EOF
$chunks
EOF
    tool console_type '{"text":"\n"}'
}

await_prompt() {
    count=$1
    prompt=$2
    while [ "$count" -gt 0 ]; do
        run 50000000
        read_console
        transcript=$(printf '%s\n' "$screen" | awk -v cmd="$typed" '
            index($0, cmd) && ($0 ~ /^LISP> / || $0 ~ /^\/> /) { seen=1; output="" }
            seen { output=output $0 "\n" }
            END { printf "%s", output }')
        if [ "$profile" -ne 0 ] && [ "$b1_clock" -eq 0 ] &&
            printf '%s\n' "$screen" | grep -q '^Lisp compiler B1: '; then
            b1_clock=$clocks
            b1_host=$(($(date +%s) - start))
            echo "B1 visible by $b1_clock guest clocks in $b1_host host seconds"
        fi
        if [ "$profile" -ne 0 ] && [ $((count % 20)) -eq 0 ]; then
            echo "Cold Lisp boot at $clocks guest clocks: $last"
        fi
        if [ "$last" = "$prompt" ]; then
            return
        fi
        if printf '%s\n' "$transcript" | grep -q '^Error: '; then
            fail "$screen"
        fi
        count=$((count - 1))
    done
    fail "expected $prompt, console at $clocks guest clocks:
$screen"
}

check_form() {
    type_text "$1"
    await_prompt "${3:-20}" 'LISP>'
    printf '%s\n' "$transcript" | grep -Fqx "$2" || fail "$screen"
}

test_language() {
    type_text ':compile /LISP/LIVE.LSP'
    await_prompt 400 'LISP>'
    check_form '(setq released nil)' 'NIL'
    check_form '(setq entered nil)' 'NIL'
    check_form "(setq old #'active)" '#<FUNCTION>'
    check_form "(setq p (%spawn #'active))" '1'
    check_form 'entered' 'T'
    check_form '(defun active () 44)' 'ACTIVE'
    check_form '(setq released t)' 'T'
    check_form '(list (%join p) (late))' '(33 44)'
    check_form '(funcall old)' '33'

    check_form '(setq c (counter 37))' '#<FUNCTION>'
    check_form '(funcall c 3)' '40'
    check_form '(funcall c 2)' '42'
    check_form '(cleanup)' '(6 7 1)'
    check_form '(lexical-go)' '3'
    check_form '(call-special 41)' '42'
    check_form '(qq-test 5)' '(4 5 6 7 . 8)'
    check_form '(local-fn)' '42'
    check_form '(data-ops)' '(2 128578 NIL T)'
    check_form '(macro-shadow)' '42'
    check_form '(multiple-value-list (macroexpand (quote (and 1 2))))' '((%AND 1 2) T)'

    check_form '(defparameter *published* 4)' '*PUBLISHED*'
    check_form '(installer 40)' 'PUBLISHED'
    check_form '(list (installed 2) *published*)' '(42 40)'
    check_form '(published)' '40'
    check_form '(function-block)' '42'
    check_form '(setq escaped (escaped-block))' '#<FUNCTION>'
    check_form '(funcall escaped)' 'Error: control-error: no active target'

    type_text ':load /LISP/STRUCTS.LSP'
    await_prompt 400 'LISP>'
    check_form '(score (make-item :a 42))' '42'
    check_form '(score "different")' '17'
}

test_iteration() {
    check_form '(defparameter *loop-item* 9)' '*LOOP-ITEM*'
    check_form '(setq *loop-effects* 0)' '0'
    type_text ':compile /LISP/ITERATE.LSP'
    await_prompt 400 'LISP>'
    check_form "(list-effects '(1 . 2))" 'Error: type-error: DOLIST requires a proper list'
    check_form '(setq cycle (list 1 2))' '(1 2)'
    check_form '(progn (rplacd (cdr cycle) cycle) nil)' 'NIL'
    check_form '(list-effects cycle)' 'Error: type-error: DOLIST requires a proper list'
    check_form '*loop-effects*' '0'
    check_form '(list (loop-list) *loop-item*)' '((42 NIL) 9)'
    check_form '(list (loop-count) *loop-item*)' '((1 2) 9)'
    check_form '(loop-return)' '(42 1 9)'
}

cp "$system_img" "$scratch/compiler.img"
if [ "$mode" = rebuild ]; then
    for artifact in COMP.B2 PRE.B2 COND.B2; do
        if "$disk_tool" "$scratch/compiler.img" get "/LISP/$artifact" "$scratch/$artifact" >/dev/null 2>&1; then
            "$disk_tool" "$scratch/compiler.img" rm "/LISP/$artifact"
        fi
    done
fi
probe=$directory/lisp/native.lsp
if [ "$mode" = seed ] || [ "$mode" = cache ]; then
    cat >"$scratch/probe.lsp" <<'EOF'
(defun native-probe (x) (values (+ x 36) x))
(defun native-forward (x) (multiple-value-list (native-probe x)))
(defun native-pair-probe (x y) (list x y (setq x (+ x 1)) x nil t))
EOF
    probe=$scratch/probe.lsp
fi
"$disk_tool" "$scratch/compiler.img" put "$probe" /LISP/PROBE.LSP
"$disk_tool" "$scratch/compiler.img" put "$directory/lisp/malformed.lsp" /LISP/BAD.LSP
if [ "$mode" != seed ]; then
    "$disk_tool" "$scratch/compiler.img" put "$directory/lisp/live.lsp" /LISP/LIVE.LSP
    "$disk_tool" "$scratch/compiler.img" put "$directory/lisp/structures.lsp" /LISP/STRUCTS.LSP
    "$disk_tool" "$scratch/compiler.img" put "$directory/lisp/iteration.lsp" /LISP/ITERATE.LSP
fi
if [ "$mode" = cache ]; then
    # One captured lambda per definition crosses all three initial compiler capacities.
    awk 'BEGIN {
        for (i = 0; i <= 32; i++)
            printf "(defun grow-%d (x) (lambda (y) (list %d %d (+ x y))))\n", i, i, 100+i
    }' >"$scratch/grow.lsp"
    "$disk_tool" "$scratch/compiler.img" put "$scratch/grow.lsp" /LISP/GROW.LSP
    "$disk_tool" "$scratch/compiler.img" put "$directory/lisp/compiler-scope.lsp" /LISP/SCOPE.LSP
fi
mkfifo "$scratch/in" "$scratch/out"
set -- "$mcp" "$kernel" --disk "$scratch/compiler.img"
if [ -n "$rebuild_disk" ]; then
    [ "$mode" = rebuild ] || fail 'a rebuild disk requires rebuild mode'
    set -- "$@" --disk-out "$scratch/rebuilt.img"
fi
"$@" <"$scratch/in" >"$scratch/out" &
pid=$!
exec 3>"$scratch/in" 4<"$scratch/out"
id=0
request initialize '{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-compiler-test","version":"1"}}'
printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}' >&3
run 50000000
run 10000000
if [ "$mode" = cache ]; then
    type_text 'run lisp'
    await_prompt 6 'LISP>'
    printf '%s\n' "$transcript" | grep -qx 'CONS-32 Lisp native REPL. Type :quit to leave.' || fail "$screen"
    if printf '%s\n' "$transcript" | grep -q '^Lisp compiler'; then
        fail "the packaged compiler rebuilt from source: $screen"
    fi
    type_text ':compile /LISP/PROBE.LSP'
    await_prompt 6 'LISP>'
    check_form '(native-forward 6)' '(42 6)' 5
    check_form '(handler-case (/ 1 0) (arithmetic-error (c) (condition-kind c)))' 'DIVISION-BY-ZERO' 5
    type_text ':compile /LISP/SCOPE.LSP'
    await_prompt 20 'LISP>'
    check_form '(cc-build-both)' '((0 7 10) (0 3))'
    type_text ':compile /LISP/GROW.LSP'
    await_prompt 80 'LISP>'
    check_form '(funcall (grow-0 3) 7)' '(0 100 10)'
    check_form '(funcall (grow-16 5) 8)' '(16 116 13)'
    check_form '(funcall (grow-32 6) 9)' '(32 132 15)'
    . "$directory/lisp/native-fast.sh"
    type_text ':quit'
    await_prompt 5 '/>'
    printf '%s\n' "$transcript" | grep -qx 'exit 0' || fail "$screen"
    exec 3>&- 4<&-
    wait "$pid"
    pid=
    echo 'Lisp compiler: packaged cache launched the native REPL and compiled the probe'
    exit 0
elif [ "$mode" = seed ] || [ "$mode" = language-seed ]; then
    type_text 'run lisp --no-debugger --repl /LISP/CONTROL.LSP /LISP/COMPILER.LSP'
    await_prompt 10 'LISP>'
else
    type_text 'run lisp'
    start=$(date +%s)
    profile=1
    # The 9.8 KB compiler previously needed 49.23B clocks. This 29.4 KB compiler can
    # grow quadratically, so allow 600B clocks for both passes and the two libraries.
    await_prompt 12000 'LISP>'
    profile=0
    duration=$(($(date +%s) - start))
    printf '%s\n' "$screen" | grep -q '^Lisp compiler B1: ' || fail "$screen"
    printf '%s\n' "$screen" | grep -qx 'Lisp compiler B2: matched B1 at distinct code addresses' || fail "$screen"
    printf '%s\n' "$screen" | grep '^Lisp '
    printf '%s\n' "$screen" | grep -qx 'CONS-32 Lisp native REPL. Type :quit to leave.' || fail "$screen"
    echo "B2 and REPL after a further $((clocks - b1_clock)) guest clocks and $((duration - b1_host)) host seconds"
    type_text ':quit'
    await_prompt 5 '/>'
    printf '%s\n' "$transcript" | grep -qx 'exit 0' || fail "$screen"
    # The semantic probes assert error returns without selecting interactive restarts.
    type_text 'run lisp --no-debugger'
    await_prompt 400 'LISP>'
    printf '%s\n' "$transcript" | grep -qx 'CONS-32 Lisp native REPL. Type :quit to leave.' || fail "$screen"
    if printf '%s\n' "$transcript" | grep -q '^Lisp compiler'; then
        fail "rebuild on second launch: $screen"
    fi
fi
type_text ':compile /LISP/PROBE.LSP'
await_prompt 100 'LISP>'
type_text '(native-probe 6)'
await_prompt 5 'LISP>'
printf '%s\n' "$transcript" | grep -qx '42' || fail "$screen"

type_text ':compile /LISP/BAD.LSP'
await_prompt 100 'LISP>'
printf '%s\n' "$transcript" | grep -Fqx 'Error: program-error: QUOTE takes one value, as in (quote red)' || fail "$screen"
type_text '(native-probe 6)'
await_prompt 5 'LISP>'
printf '%s\n' "$transcript" | grep -qx '42' || fail "$screen"
type_text '(native-unpublished)'
await_prompt 5 'LISP>'
printf '%s\n' "$transcript" | grep -qx 'Error: undefined-function' || fail "$screen"

if [ "$mode" != seed ]; then
    test_language
    test_iteration
else
    check_form '(native-forward 6)' '(42 6)'
    check_form '(native-pair-probe 6 8)' '(6 8 7 7 NIL T)'
    check_form '(defun native-probe (&optional (x 0)) (values (+ 37 x) x))' 'NATIVE-PROBE' 100
    check_form '(native-forward 6)' '(43 6)'
    check_form '(defun native-probe () 19)' 'NATIVE-PROBE' 100
    check_form '(native-forward 6)' 'Error: program-error: wrong number of native Lisp arguments'
fi
if [ "$mode" = rebuild ]; then
    check_form '(handler-case (/ 1 0) (arithmetic-error (c) (condition-kind c)))' 'DIVISION-BY-ZERO'
    check_form "(restart-case (invoke-restart 'pick 42) (pick (x) x))" '42'
fi

type_text ':quit'
await_prompt 5 '/>'
printf '%s\n' "$transcript" | grep -qx 'exit 0' || fail "$screen"
type_text 'run /BIN/TST/LISPMOD'
await_prompt 5 '/>'
printf '%s\n' "$transcript" | grep -qx 'C32M string scalar validation passed.' || fail "$screen"
printf '%s\n' "$transcript" | grep -qx 'C32M tail entry validation passed.' || fail "$screen"
printf '%s\n' "$transcript" | grep -qx 'exit 0' || fail "$screen"
exec 3>&- 4<&-
wait "$pid"
pid=
echo 'Lisp compiler: native function completed with 42'

if [ -n "$rebuild_disk" ]; then
    for artifact in COMP.B1 COMP.B2 PRE.B2 COND.B2; do
        "$disk_tool" "$scratch/rebuilt.img" get "/LISP/$artifact" "$scratch/$artifact"
        [ -s "$scratch/$artifact" ] || fail "$artifact is empty"
    done
    cmp "$scratch/COMP.B1" "$scratch/COMP.B2"
    mv "$scratch/rebuilt.img" "$rebuild_disk"
    echo "Lisp compiler: verified the guest artifacts on $rebuild_disk"
fi

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
