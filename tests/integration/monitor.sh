#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

trace=$("$1")
retired=$(printf '%s\n' "$trace" | awk '/^clock / {print $4}')
expected=$(printf '%s\n' 000 001 002 003 004 005 008 009)
test "$retired" = "$expected"
printf '%s\n' "$trace" | grep -qx 'Halted at uPC=009 after 9 clocks   A0=1 A1=2 A2=3 M0=2 M1=33'

report=$("$1" --sequencer-state)
test "$(printf '%s\n' "$report" | grep -c '^SEQ [0-3]  Idle  PC 0  pair 0 .* wait none ')" = 4
test "$(printf '%s\n' "$trace" | grep -c '^SEQ ')" = 0

status=0
message=$("$1" '' 2>&1) || status=$?
test "$status" -eq 2
test "$message" = 'Image path must be non-empty'

# The 10,000-pass packed loop exceeds the 4,096-clock limit of --clocks.
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
cat > "$scratch/loop.s32" <<'PROGRAM'
.version 6
    LIT 10000
spin:
    LIT 1
    SUB
    DUP
    JZ done
    JMP spin
done:
    HALT
PROGRAM
"$2" asm "$scratch/loop.s32" > "$scratch/loop.c32n"
total=$("$1" --native "$scratch/loop.c32n" --max-clocks 4000000 | sed -n 's/^Halted .* after \([0-9]*\) clocks.*/\1/p')
test -n "$total"
test "$total" -gt 4096
"$1" --native "$scratch/loop.c32n" --max-clocks "$((total + 100))" | grep -q '^Halted at'
"$1" --native "$scratch/loop.c32n" --profile "$scratch/profile.json" > "$scratch/out"
grep -q '^Halted at' "$scratch/out"
if grep -q '^clock ' "$scratch/out"; then
    exit 1
fi
jq -e --argjson total "$total" '
    .version == 1 and (.active | not) and .start_clock == 0 and .end_clock == $total and
    .dispatches == 50001 and .trailing_opcode == 0 and .trailing_clocks == 1 and .next_opcode == 256 and
    .leading_clocks + .attributed_clocks + .trailing_clocks == $total and
    ([.opcodes[].dispatches] | add) == 50001 and ([.opcodes[].completed_intervals] | add) == 50000 and
    (.["attributed_clocks"] as $clocks | ([.opcodes[].clocks] | add) == $clocks) and
    ([.opcodes[] | select(.mnemonic == "JMP") | .dispatches] == [9999])
' "$scratch/profile.json" >/dev/null
status=0
"$1" --native "$scratch/loop.c32n" --max-clocks "$((total / 2))" --profile "$scratch/partial.json" \
    > "$scratch/out" 2> "$scratch/err" || status=$?
test "$status" -eq 1
grep -q 'Clock budget exhausted' "$scratch/err"
grep -q ' at uPC=.* after ' "$scratch/out"
jq -e --argjson end "$((total / 2))" '(.active | not) and .end_clock == $end and .dispatches < 50001' \
    "$scratch/partial.json" >/dev/null
status=0
"$1" --native "$scratch/loop.c32n" --clocks 100 --max-clocks 100 > /dev/null 2> "$scratch/err" || status=$?
test "$status" -eq 2
grep -q 'either --clocks or --max-clocks' "$scratch/err"
status=0
"$1" --native "$scratch/loop.c32n" --max-clocks 4294967296 > /dev/null 2> "$scratch/err" || status=$?
test "$status" -eq 2

cat > "$scratch/vblank.s32" <<'PROGRAM'
.version 6
spin:
    JMP spin
PROGRAM
"$2" asm "$scratch/vblank.s32" > "$scratch/vblank.c32n"
"$1" --native "$scratch/vblank.c32n" --vblanks 8 --wav "$scratch/vblank.wav" \
    --save "$scratch/vblank.c32s" > "$scratch/out"
grep -q ' after 2133334 clocks ' "$scratch/out"
grep -qx 'Video: frames=8 published=0 render_edges=0 sprite_samples=0 dropped=0' "$scratch/out"
# Eight blanks produce 5,880 stereo PCM frames, more than the audio ring can hold.
test "$(wc -c < "$scratch/vblank.wav" | tr -d ' ')" -eq 23564
"$1" --restore "$scratch/vblank.c32s" --vblanks 1 > "$scratch/out"
grep -q ' after 2400000 clocks ' "$scratch/out"
grep -qx 'Video: frames=9 published=0 render_edges=0 sprite_samples=0 dropped=0' "$scratch/out"

for count in 0 100001 malformed; do
    status=0
    "$1" --vblanks "$count" > /dev/null 2> "$scratch/err" || status=$?
    test "$status" -eq 2
done
for clock_option in --clocks --max-clocks; do
    status=0
    "$1" --vblanks 1 "$clock_option" 100 > /dev/null 2> "$scratch/err" || status=$?
    test "$status" -eq 2
    grep -q -- '--vblanks cannot be combined' "$scratch/err"
done

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
