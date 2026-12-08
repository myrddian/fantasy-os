#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: selfhost.sh MONITOR SELFHOST-KERNEL SELFHOST-IMG OUT-IMG KERNEL DISK-TOOL HOST-CC HOST-LD LIBC CC-PROGRAM
#        OBJECT...
# The self-hosting proof (ADR 0015). The self-host kernel boots SELFHOST-IMG, runs /BIN/MAKE in
# /SRC/CC, whose MAKEFILE builds the compiler from its own sources with /BIN/CC and /BIN/LD, and
# halts with TOS 600D only when make exits 0. Every object the machine wrote, and the linked
# /SRC/CC/CC, must equal byte for byte the host's per-file build of the same sources: OBJECT... and
# CC-PROGRAM, which cons32cc compiled one file at a time and cons32-ld linked. The machine-built
# compiler then replaces /BIN/CC, and the ordinary kernel boots that disk with CCBUILD as its
# session, which compiles, links and runs /SRC/T/hello.c with it, as kernel/cc_ld.sh does. Any
# step that fails, runs out of clocks or differs fails the test and names the step. OUT-IMG keeps
# the disk the machine wrote, with the machine-built compiler as /BIN/CC, and boots to the shell.
set -eu

monitor=$1
selfhost_kernel=$2
selfhost_img=$3
out_img=$4
kernel=$5
disk_tool=$6
# The host build of /SRC/T runs in another directory, so these become absolute paths.
host_cc=$(cd "$(dirname "$7")" && pwd)/$(basename "$7")
host_ld=$(cd "$(dirname "$8")" && pwd)/$(basename "$8")
libc=$(cd "$(dirname "$9")" && pwd)/$(basename "$9")
cc_program=${10}
shift 10
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

# The monitor takes at most 4,294,967,295 clocks in one run, and make in /SRC/CC needs more, so
# the run goes in chunks: each saves a snapshot, which holds the disk, and the next restores it.
CHUNK_CLOCKS=4000000000
# make finishes after 20,151,762,814 clocks, in 6 chunks; 8 allow about 1.6 times that (README).
MAX_CHUNKS=8
# CCBUILD finishes about 173,000,000 clocks after reset, as in kernel/cc_ld.sh.
BUILD_CLOCKS=300000000

fail() {
    echo "selfhost: $*" >&2
    exit 1
}

[ "$#" -gt 0 ] || fail "no host objects to compare"
# A disk left by an earlier run must not stand in for this one.
rm -f "$out_img"

# run_chunk N: runs chunk N of the make run, from the self-host kernel and image for chunk 1 and
# from the snapshot of chunk N - 1 after it, and writes the snapshot and the disk of chunk N.
# Returns 0 when the machine halted and 1 when the chunk ran out of clocks; anything else fails.
run_chunk() {
    if [ "$1" -eq 1 ]; then
        set -- "$1" --native "$selfhost_kernel" --disk "$selfhost_img"
    else
        set -- "$1" --restore "$scratch/chunk$(($1 - 1)).c32s"
    fi
    n=$1
    shift
    status=0
    "$monitor" "$@" --max-clocks "$CHUNK_CLOCKS" --save "$scratch/chunk$n.c32s" \
        --text "$scratch/make.txt" --disk-out "$out_img" \
        >"$scratch/make.out" 2>"$scratch/make.err" || status=$?
    if [ "$n" -gt 1 ]; then
        rm -f "$scratch/chunk$((n - 1)).c32s"
    fi
    if [ "$status" -eq 0 ] && grep -q '^Halted at ' "$scratch/make.out"; then
        return 0
    fi
    grep -q '^Clock budget exhausted after ' "$scratch/make.err" ||
        fail "chunk $n of the make run failed: $(cat "$scratch/make.err") $(cat "$scratch/make.txt")"
    return 1
}

# Step 1: make on CONS-32. The kernel halts once make ends, with 600D only when it exited 0, and
# prints its exit code first. Only a run from an image prints the TOS, so the line decides.
started=$(date +%s)
chunk=1
while ! run_chunk "$chunk"; do
    [ "$chunk" -lt "$MAX_CHUNKS" ] ||
        fail "make in /SRC/CC did not finish in $MAX_CHUNKS chunks of $CHUNK_CLOCKS clocks: $(cat "$scratch/make.txt")"
    chunk=$((chunk + 1))
done
seconds=$(($(date +%s) - started))
if grep -q ' TOS=' "$scratch/make.out"; then
    grep -q ' TOS=0000600D$' "$scratch/make.out" || fail "the self-host kernel did not halt with 600D"
fi
grep -q '^SELFHOST make: exit 0 ' "$scratch/make.txt" ||
    fail "make in /SRC/CC did not exit 0: $(cat "$scratch/make.txt")"
clocks=$(sed -n 's/^Halted at .* after \([0-9]*\) clocks.*/\1/p' "$scratch/make.out")
echo "selfhost: make in /SRC/CC ran $clocks clocks in $chunk chunks and $seconds s"

# Step 2: every object and the linked compiler equal the host's.
for object in "$@"; do
    name=$(basename "$object")
    "$disk_tool" "$out_img" get "/SRC/CC/$name" "$scratch/machine.o" ||
        fail "the machine wrote no /SRC/CC/$name"
    cmp "$scratch/machine.o" "$object" || fail "/SRC/CC/$name from the machine differs from $object"
done
"$disk_tool" "$out_img" get /SRC/CC/CC "$scratch/CC" || fail "the machine wrote no /SRC/CC/CC"
cmp "$scratch/CC" "$cc_program" || fail "/SRC/CC/CC from the machine differs from $cc_program"
echo "selfhost: $# objects and CC equal the host's"

# Step 3: the machine-built compiler as /BIN/CC compiles, links and runs /SRC/T/hello.c.
"$disk_tool" "$out_img" rm /BIN/CC || fail "cannot remove /BIN/CC from $out_img"
"$disk_tool" "$out_img" put "$scratch/CC" /BIN/CC || fail "cannot install the machine-built CC as /BIN/CC"
"$disk_tool" "$out_img" rm /SYS/BOOT.CFG || fail "cannot remove /SYS/BOOT.CFG from $out_img"
printf 'SESSION=/BIN/TST/CCBUILD\n' >"$scratch/ccbuild.cfg" || fail "cannot write the CCBUILD BOOT.CFG"
"$disk_tool" "$out_img" put "$scratch/ccbuild.cfg" /SYS/BOOT.CFG ||
    fail "cannot set CCBUILD as the session of $out_img"
"$monitor" --native "$kernel" --max-clocks "$BUILD_CLOCKS" --text "$scratch/ccbuild.txt" \
    --disk "$out_img" --disk-out "$scratch/ccbuild-out.img" \
    >"$scratch/ccbuild.out" 2>"$scratch/ccbuild.err" || true
grep -q '^Clock budget exhausted after ' "$scratch/ccbuild.err" ||
    fail "the CCBUILD run did not end at its clock budget: $(cat "$scratch/ccbuild.err")"
grep -q '^CCBUILD done *$' "$scratch/ccbuild.txt" ||
    fail "the machine-built CC did not build and run HELLO: $(cat "$scratch/ccbuild.txt")"
grep -q '^Hello from /SRC/T/HELLO, linked on CONS-32 *$' "$scratch/ccbuild.txt" ||
    fail "HELLO did not print its greeting: $(cat "$scratch/ccbuild.txt")"

# OUT-IMG boots to the shell again, as the system disk does, with the machine-built /BIN/CC.
"$disk_tool" "$out_img" rm /SYS/BOOT.CFG || fail "cannot remove the CCBUILD BOOT.CFG from $out_img"
printf 'SESSION=/BIN/SHELL\n' >"$scratch/shell.cfg" || fail "cannot write the shell BOOT.CFG"
"$disk_tool" "$out_img" put "$scratch/shell.cfg" /SYS/BOOT.CFG ||
    fail "cannot restore the shell as the session of $out_img"
"$disk_tool" "$out_img" get /SYS/BOOT.CFG "$scratch/boot.cfg" || fail "$out_img has no /SYS/BOOT.CFG"
cmp -s "$scratch/boot.cfg" "$scratch/shell.cfg" ||
    fail "$out_img does not boot to /BIN/SHELL: $(cat "$scratch/boot.cfg")"

mkdir "$scratch/host"
cp -R "$here/kernel/src-t/." "$scratch/host/"
(
    cd "$scratch/host"
    "$host_cc" hello.c
    "$host_cc" -I INC util_with_long_name.HC
    "$host_ld" --libc "$libc" -o HELLO hello.o util_with_long_name.o
) || fail "the host build of /SRC/T failed"
for name in hello.o util_with_long_name.o HELLO; do
    "$disk_tool" "$scratch/ccbuild-out.img" get "/SRC/T/$name" "$scratch/machine-$name" ||
        fail "the machine-built CC wrote no /SRC/T/$name"
    cmp "$scratch/machine-$name" "$scratch/host/$name" ||
        fail "/SRC/T/$name from the machine-built CC differs from the host's"
done

echo "selfhost: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
