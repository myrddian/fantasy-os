#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

trace=$("$1" "$2")
printf '%s\n' "$trace" | grep -Fx 'clock 05  BUS Write [00000004] lanes=F data=FFFFFFFF WAIT' >/dev/null
printf '%s\n' "$trace" | grep -Fx 'clock 06  BUS Write [00000004] lanes=F data=FFFFFFFF READY' >/dev/null
printf '%s\n' "$trace" | grep -Fx 'clock 08  BUS Write [00000004] lanes=2 data=00000100 WAIT' >/dev/null
printf '%s\n' "$trace" | grep -Fx 'clock 09  BUS Write [00000004] lanes=2 data=00000100 READY' >/dev/null
printf '%s\n' "$trace" | grep -Fx 'clock 11  BUS Read [00000004] lanes=F WAIT' >/dev/null
printf '%s\n' "$trace" | grep -Fx 'clock 12  BUS Read [00000004] lanes=F READY data=FFFF01FF' >/dev/null
printf '%s\n' "$trace" | grep -Fx 'Halted at uPC=005 after 13 clocks   A0=4 A1=0 A2=4294902271 M0=4294967295 M1=0' >/dev/null

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

partial=$("$1" --clocks 5 --save "$scratch/pending.c32s" "$2")
printf '%s\n' "$partial" | grep -F 'Bus_Wait at uPC=002 after 5 clocks' >/dev/null
resumed=$("$1" --restore "$scratch/pending.c32s")
expected=$(printf '%s\n' "$trace" | sed -n '/^clock 06/,$p')
actual=$(printf '%s\n' "$resumed" | sed '1d')
test "$expected" = "$actual"

"$1" --save "$scratch/full.c32s" "$2" >/dev/null
"$1" --restore "$scratch/pending.c32s" --save "$scratch/replayed.c32s" >/dev/null
cmp "$scratch/full.c32s" "$scratch/replayed.c32s"

cp "$scratch/pending.c32s" "$scratch/invalid.c32s"
# Phase 1 (the retired Read phase) is word 0 of the CPU block, at byte 32 after the RAM size and
# the machine configuration.
printf '\001' | dd of="$scratch/invalid.c32s" bs=1 seek=32 conv=notrunc 2>/dev/null
if "$1" --restore "$scratch/invalid.c32s" > "$scratch/output" 2>&1; then
    echo "Monitor accepted an invalid snapshot phase" >&2
    exit 1
fi
grep -F 'invalid CONS-32 snapshot' "$scratch/output" >/dev/null

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
