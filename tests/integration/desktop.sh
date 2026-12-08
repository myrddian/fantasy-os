#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Checks the desktop's --disk, --disk-out, --debug and --symbols options with a dummy display.
#
# Test hook: with CONS32_DEBUG_SMOKE set to a non-empty value, the desktop opens the debug window
# before its first frame, renders one debug frame, closes the window and reports it on standard
# error. It has no other effect; the run's output and frame must equal a run without it.
# Usage: sh tests/integration/desktop.sh build/cons32-desktop build/cons32-disk build/disk-read.c32n \
#            build/devices-demo.c32n build/kernel.o
set -eu

desktop=$1
disk_tool=$2
program=$3
writer=$4
kernel_object=$5
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "desktop.sh: $*" >&2
    exit 1
}

# expect_exit STATUS MESSAGE ARGUMENT...: the desktop exits with STATUS and its standard error has MESSAGE.
expect_exit() {
    want=$1
    text=$2
    shift 2
    status=0
    "$desktop" "$@" > "$scratch/stdout" 2> "$scratch/stderr" || status=$?
    [ "$status" = "$want" ] || fail "$*: status $status, expected $want"
    grep -F -- "$text" "$scratch/stderr" > /dev/null || fail "$*: no '$text' in $(cat "$scratch/stderr")"
}

"$disk_tool" "$scratch/source.img" format
"$desktop" --once --disk "$scratch/source.img" "$program" > "$scratch/stdout"
grep -F "Presented 640 x 480" "$scratch/stdout" > /dev/null || fail "the program did not finish"
[ ! -e "$scratch/out.img" ] || fail "an image was written without --disk-out"

# The program only reads, so the exported medium equals the loaded one.
"$desktop" --once --disk "$scratch/source.img" --disk-out "$scratch/out.img" "$program" > /dev/null
cmp "$scratch/source.img" "$scratch/out.img" || fail "exported medium differs"

# The devices demo writes sector 2, and --disk-out exports it on exit.
"$desktop" --once --disk "$scratch/source.img" --disk-out "$scratch/written.img" "$writer" > /dev/null
[ "$(wc -c < "$scratch/written.img" | tr -d ' ')" = 33554432 ] || fail "exported size"
[ "$(od -An -tx1 -j 1024 -N 4 "$scratch/written.img" | tr -d ' \n')" = 44332211 ] || fail "sector 2 not exported"
cmp "$scratch/source.img" "$scratch/written.img" > /dev/null && fail "the write left no trace"

# Opening, drawing and closing the debug window leaves the run unchanged (Review Focus 1), both when
# the desktop runs whole frames of clocks and when it counts vblanks.
for mode in "" "--vblanks 3"; do
    # shellcheck disable=SC2086
    "$desktop" --once $mode --frame "$scratch/plain.ppm" "$writer" > "$scratch/plain.out"
    # shellcheck disable=SC2086
    CONS32_DEBUG_SMOKE=1 "$desktop" --once $mode --frame "$scratch/debug.ppm" "$writer" \
        > "$scratch/debug.out" 2> "$scratch/debug.err"
    grep -F "debug window: rendered 1600 x 1000" "$scratch/debug.err" > /dev/null ||
        fail "the hook drew no debug frame: $(cat "$scratch/debug.err")"
    cmp "$scratch/plain.out" "$scratch/debug.out" || fail "the debug window changed the run ($mode)"
    cmp "$scratch/plain.ppm" "$scratch/debug.ppm" || fail "the debug window changed the frame ($mode)"
done

head -c 100 /dev/zero > "$scratch/unaligned.img"
expect_exit 1 "absent.img" --once --disk "$scratch/absent.img" "$program"
expect_exit 1 "is 100 bytes, but it must be 33554432 bytes (32 MiB)" \
    --once --disk "$scratch/unaligned.img" "$program"
expect_exit 2 "Usage" --once --disk-out "$scratch/out.img" "$program"
expect_exit 2 "Usage" --once --disk "$scratch/source.img"
expect_exit 2 "Usage" --once --disk "$scratch/source.img" --disk "$scratch/source.img" "$program"
expect_exit 2 "Usage" --once "$program" "$program"
# --once with --debug would wait forever at the first instruction.
expect_exit 2 "Usage" --debug --once "$program"
expect_exit 2 "Usage" --once --debug "$program"
expect_exit 2 "Usage" --debug --debug "$program"
expect_exit 2 "Usage"

# --ram-mib takes whole MiB from 16 to 256, once. The run and its frame do not depend on it.
for size in 15 257 17.5; do
    expect_exit 2 "Usage" --once --ram-mib "$size" "$writer"
done
expect_exit 2 "Usage" --once --ram-mib 32 --ram-mib 32 "$writer"
"$desktop" --once --ram-mib 32 --frame "$scratch/ram32.ppm" "$writer" > "$scratch/ram32.out" ||
    fail "--ram-mib 32 did not run"
"$desktop" --once --frame "$scratch/ram16.ppm" "$writer" > "$scratch/ram16.out"
cmp "$scratch/ram16.out" "$scratch/ram32.out" || fail "--ram-mib 32 changed the run"
cmp "$scratch/ram16.ppm" "$scratch/ram32.ppm" || fail "--ram-mib 32 changed the frame"

# --symbols takes a packed ELF v2 object once. Another file is a usage error that names it, and the
# symbols do not change a run.
printf 'not an object\n' > "$scratch/symbols.txt"
expect_exit 2 "$scratch/symbols.txt: not a CONS-32 packed ELF v2 object" --once --symbols "$scratch/symbols.txt" "$writer"
expect_exit 2 "Usage" --once --symbols "$scratch/symbols.txt" "$writer"
expect_exit 1 "absent.o" --once --symbols "$scratch/absent.o" "$writer"
expect_exit 2 "Usage" --once --symbols "$kernel_object" --symbols "$kernel_object" "$writer"
"$desktop" --once --symbols "$kernel_object" --frame "$scratch/symbols.ppm" "$writer" > "$scratch/symbols.out" ||
    fail "--symbols did not run"
cmp "$scratch/ram16.out" "$scratch/symbols.out" || fail "--symbols changed the run"
cmp "$scratch/ram16.ppm" "$scratch/symbols.ppm" || fail "--symbols changed the frame"

echo "desktop: ok"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
