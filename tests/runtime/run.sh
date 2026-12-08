#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: run.sh CC MONITOR RUNTIME-DIR
# Unit tests of the runtime's buddy heap (compiler/runtime/buddy.c, buddy_blocks.c and
# buddy_resize.c).
# buddy_test.c is compiled with them by cons32cc, as a bare-metal program, and run in the monitor.
# It halts with TOS 0 when every test passes, or with the source line of the first failed check,
# which it also prints.
set -eu

cc=$1
monitor=$2
runtime=$3
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "runtime: $*" >&2
    exit 1
}

"$cc" --compile-all "$here/buddy_test.c" "$here/buddy_misuse_test.c" "$runtime/buddy.c" \
    "$runtime/buddy_blocks.c" "$runtime/buddy_resize.c" -o "$scratch/buddy.c32n" ||
    fail "buddy_test.c did not compile"
status=0
"$monitor" --native "$scratch/buddy.c32n" --max-clocks 200000000 --text "$scratch/screen.txt" \
    >"$scratch/run.out" 2>"$scratch/run.err" || status=$?
[ "$status" -eq 0 ] || fail "run failed: $(cat "$scratch/run.err")"
grep -q '^Halted at ' "$scratch/run.out" || fail "buddy tests did not halt: $(cat "$scratch/run.out")"
grep -q ' TOS=00000000$' "$scratch/run.out" ||
    fail "buddy tests failed: $(grep ' TOS=' "$scratch/run.out"): $(grep FAIL "$scratch/screen.txt")"
grep -q '^buddy: all tests passed' "$scratch/screen.txt" || fail "no pass line: $(cat "$scratch/screen.txt")"
echo "runtime: buddy tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
