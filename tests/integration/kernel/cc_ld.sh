#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: cc_ld.sh MCP MONITOR KERNEL.c32n CC LD DISK-TOOL SYSTEM-IMG LIBC
# The compiler and ld as CONS-32 programs (ADR 0015), /BIN/CC and /BIN/LD on the system disk.
# Session 1 drives the shell through MCP, as shell.sh does: in /SRC/T it compiles hello.c, whose
# headers come from /SYS/INCLUDE and the current directory, and util_with_long_name.HC, a FAT v2
# name with a header found through -I, links them with LD and runs the result. The MCP disk is
# read-only, so the monitor then runs the same steps from a session program, CCBUILD, and writes
# its disk out. The objects and the program that CC and LD wrote on the machine must equal, byte
# for byte, what the host's cons32cc and cons32-ld, with the C library LIBC, write for the same
# files. Session 3 runs LD and
# CC out of memory and asks CC for an image, which it cannot build on CONS-32. Session 4 links with
# --nostdlib, and the program is refused at load for the library name it needs first.
set -eu

mcp=$1
monitor=$2
kernel=$3
# The host build runs in another directory, so these three become absolute paths.
cc=$(cd "$(dirname "$4")" && pwd)/$(basename "$4")
ld=$(cd "$(dirname "$5")" && pwd)/$(basename "$5")
disk_tool=$6
system_img=$7
libc=$(cd "$(dirname "$8")" && pwd)/$(basename "$8")
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"cc-ld-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000  # one shell command
CHUNK_CLOCKS=50000000 # the most one run_until may take
CC_LOAD_TAIL_CLOCKS=35000000 # CC loads and starts; it still runs here from 20M (ADR 0034)
# Allow the cold boot, two guest compiles and a guest link in one monitor run.
BUILD_CLOCKS=300000000

# shellcheck source=tests/integration/kernel/session.sh
. "$here/session.sh"

fail() {
    echo "cc_ld: $*" >&2
    exit 1
}

# run_for N: runs N chunks of CHUNK_CLOCKS.
run_for() {
    n=$1
    while [ "$n" -gt 0 ]; do
        clocks "$CHUNK_CLOCKS"
        n=$((n - 1))
    done
}

# type_line TEXT: types TEXT and Enter, in pieces that fit the input FIFO's 32 entries, with time
# for the shell to take each piece.
type_line() {
    printf '%s\n' "$1" | fold -w 24 >"$scratch/pieces"
    while IFS= read -r piece; do
        keys "$piece"
        clocks "$STEP_CLOCKS"
    done <"$scratch/pieces"
    keys '\n'
}

# Session 1: compile, link and run in the shell. CC loads with its own request of 64 heap pages,
# which task_list shows while it runs.
start build
cmd 'cd /SRC/T'
type_line 'run CC hello.c'
clocks "$CC_LOAD_TAIL_CLOCKS"
call task_list
run_for 4
screen
type_line 'run CC -I INC util_with_long_name.HC'
run_for 3
screen
type_line 'run LD -o HELLO hello.o util_with_long_name.o'
run_for 1
screen
cmd 'run ./HELLO'
cmd 'ls -1'
finish

expect_lines 1 '/> cd /SRC/T' '/SRC/T>'
jq -e -s 'map(select(.id == 2001))[0].result.structuredContent.tasks |
    any(.[]; .name == "CC" and .pages == 64)' "$out" >/dev/null ||
    fail "CC does not run with 64 heap pages: $(jq -s -c 'map(select(.id == 2001))' "$out")"
expect_lines 2 '/SRC/T> run CC hello.c' '/SRC/T>' "exit 0"
expect_lines 3 '/SRC/T> run CC -I INC util_with_long_name.HC' '/SRC/T>' "exit 0"
expect_lines 4 '/SRC/T> run LD -o HELLO hello.o util_with_long_name.o' '/SRC/T>' "exit 0"
expect_lines 5 '/SRC/T> run ./HELLO' '/SRC/T>' "Hello from ./HELLO, linked on CONS-32" \
    "twice 6, argc 1" "exit 7"
expect 6 '/SRC/T> ls -1' 'any(.[]; startswith("hello.o")) and any(.[]; startswith("util_with_long_name.o")) and
    any(.[]; startswith("HELLO"))'

# The host's objects and program for the same files, compiled in a copy of /SRC/T.
mkdir "$scratch/host"
cp -R "$here/src-t/." "$scratch/host/"
(
    cd "$scratch/host"
    "$cc" hello.c
    "$cc" -I INC util_with_long_name.HC
    "$ld" --libc "$libc" -o HELLO hello.o util_with_long_name.o
) || fail "the host build of /SRC/T failed"

# Session 2: CCBUILD, as the session in the monitor, runs the same steps with the default heap.
# The run ends at the clock budget, as the kernel never halts, and the disk is written out then.
cp "$system_img" "$scratch/ccbuild.img"
"$disk_tool" "$scratch/ccbuild.img" rm /SYS/BOOT.CFG
printf 'SESSION=/BIN/TST/CCBUILD\n' >"$scratch/ccbuild.cfg"
"$disk_tool" "$scratch/ccbuild.img" put "$scratch/ccbuild.cfg" /SYS/BOOT.CFG
"$monitor" --native "$kernel" --max-clocks "$BUILD_CLOCKS" --text "$scratch/ccbuild.txt" \
    --disk "$scratch/ccbuild.img" --disk-out "$scratch/ccbuild-out.img" \
    >"$scratch/ccbuild.out" 2>"$scratch/ccbuild.err" || true
grep -q '^Clock budget exhausted after ' "$scratch/ccbuild.err" ||
    fail "the CCBUILD run did not end at its clock budget: $(cat "$scratch/ccbuild.err")"
grep -q '^CCBUILD done *$' "$scratch/ccbuild.txt" || fail "CCBUILD did not finish: $(cat "$scratch/ccbuild.txt")"
for name in hello.o util_with_long_name.o HELLO; do
    "$disk_tool" "$scratch/ccbuild-out.img" get "/SRC/T/$name" "$scratch/machine-$name" ||
        fail "the machine wrote no /SRC/T/$name"
    cmp "$scratch/machine-$name" "$scratch/host/$name" ||
        fail "/SRC/T/$name from the machine differs from the host's"
done

# Session 3: with growing heaps (spec/abi/kernel-v2.md#task-heaps) a program runs out of memory only
# when the pool does, so HOG first takes all of it but 400 pages, enough to start LD or CC with its
# heap request of 64 pages and then little more. A 3.2 MiB input exists but cannot be held, which
# LD reports as out of memory rather than as a file it cannot read. A 420 KB source fits in what
# is left but leaves CC too little to compile in, and CC names itself CC in its message. CC builds
# no image on CONS-32, which has no runtime sources, and says so.
cp "$system_img" "$scratch/oom.img"
# This session uses HOG to fill RAM. Leave disk space for both large files.
"$disk_tool" "$scratch/oom.img" ls /BIN/TST >"$scratch/oom-tests"
tab=$(printf '\t')
while IFS="$tab" read -r entry remainder; do
    if [ "$entry" != HOG ]; then
        "$disk_tool" "$scratch/oom.img" rm "/BIN/TST/$entry"
    fi
done <"$scratch/oom-tests"
dd if=/dev/zero of="$scratch/BIG.o" bs=1024 count=3200 2>/dev/null
"$disk_tool" "$scratch/oom.img" put "$scratch/BIG.o" /SRC/T/BIG.o
awk 'BEGIN { for (i = 0; i < 60000; i++) print "int a;" }' >"$scratch/BIG.c"
"$disk_tool" "$scratch/oom.img" put "$scratch/BIG.c" /SRC/T/BIG.c
start oom
cmd 'cd /SRC/T'
cmd 'run /BIN/TST/HOG 400 &'
type_line 'run LD -o BIG BIG.o'
run_for 1
screen
type_line 'run CC BIG.c'
run_for 10
screen
type_line 'run CC --compile-all hello.c'
run_for 1
clocks "$CC_LOAD_TAIL_CLOCKS"
screen
finish "$scratch/oom.img"
expect_lines 2 '/SRC/T> run /BIN/TST/HOG 400 &' '/SRC/T>' "task 3 started"
expect_lines 3 '/SRC/T> run LD -o BIG BIG.o' '/SRC/T>' "ld: BIG.o: out of memory" "exit 1"
expect_lines 4 '/SRC/T> run CC BIG.c' '/SRC/T>' "CC: error: out of memory" "exit 1"
expect_lines 5 '/SRC/T> run CC --compile-all hello.c' '/SRC/T>' \
    "cons32cc: error: --compile-all without -c is not supported on CONS-32" "exit 1"

# Session 4: --nostdlib links no library, and the kernel exports none of its names, so the program
# that results is refused at load. It imports __cc_libc_init, so the message says to link it.
start bare
cmd 'cd /SRC/T'
type_line 'run CC hello.c'
run_for 5
type_line 'run LD --nostdlib -o BARE hello.o'
run_for 1
screen
cmd 'run ./BARE'
finish
expect_lines 2 '/SRC/T> run LD --nostdlib -o BARE hello.o' '/SRC/T>' "exit 0"
expect_lines 3 '/SRC/T> run ./BARE' '/SRC/T>' "TaskRun: BARE is not linked with the C library; link it with LD" \
    "error: cannot run './BARE': it needs a symbol nobody exports"

echo "cc_ld: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
