#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: pool.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# The page pool of kernel interface v2 (spec/abi/kernel-v2.md#page-pool) on the real kernel and a
# 16 MiB RAM, driven through the shell as shell.sh does. Session 1 runs a 5 MiB program file,
# HELLO padded with zeros, which TaskRun reads into the pool: the 1 MiB system heap that held
# program files before could not. Session 2 runs CC and LD at the same time, each with its own
# request of 64 heap pages: CC compiles in the background while LD links in the foreground, and
# both end with exit code 0, which their free task table entries keep.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"pool-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000  # one shell command
CC_LOAD_TAIL_CLOCKS=35000000 # the background CC loads and starts; 20M to 50M overlap LD (ADR 0034)
LD_START_CLOCKS=20000000 # loading LD beside the background CC
OVERLAP_PROBE_CLOCKS=500000 # sample the task table while the short link can still be running
CHUNK_CLOCKS=50000000 # the most one run_until may take
BIG_BYTES=5242880 # 5 MiB

# shellcheck source=tests/integration/kernel/session.sh
. "$here/session.sh"

fail() {
    echo "pool: $*" >&2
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

# type_line TEXT: types TEXT and Enter, in pieces that fit the input FIFO's 32 entries.
type_line() {
    printf '%s\n' "$1" | fold -w 24 >"$scratch/pieces"
    while IFS= read -r piece; do
        keys "$piece"
        clocks "$STEP_CLOCKS"
    done <"$scratch/pieces"
    keys '\n'
}

# Session 1: /BIN/TST/BIG5 is HELLO followed by zeros up to 5 MiB, which the loader ignores.
# Use a fresh medium so unrelated programs cannot take the space needed by this fixture.
"$disk_tool" "$system_img" get /BIN/SHELL "$scratch/SHELL"
"$disk_tool" "$system_img" get /BIN/TST/HELLO "$scratch/BIG5"
"$disk_tool" "$scratch/big.img" format
"$disk_tool" "$scratch/big.img" mkdir /BIN
"$disk_tool" "$scratch/big.img" mkdir /BIN/TST
"$disk_tool" "$scratch/big.img" put "$scratch/SHELL" /BIN/SHELL
size=$(wc -c <"$scratch/BIG5")
head -c $((BIG_BYTES - size)) /dev/zero >>"$scratch/BIG5"
[ "$(wc -c <"$scratch/BIG5")" -eq "$BIG_BYTES" ] || fail "BIG5 is not 5 MiB"
"$disk_tool" "$scratch/big.img" put "$scratch/BIG5" /BIN/TST/BIG5
start big
type_line 'run /BIN/TST/BIG5'
run_for 6
screen
finish "$scratch/big.img"
expect_lines 1 '/> run /BIN/TST/BIG5' '/>' "HELLO from HolyC32" "exit 0"

# The task table's address, from the info block, for reading the ended tasks' entries.
start info
call memory_read '{"address":4096,"count":4}'
finish
tasks=$(jq -s 'map(select(.id == 2001))[0].result.structuredContent.values[3]' "$out")

# Session 2: ids go in turn, so after kernel 1, SHELL 2 and the two compiles 3 and 4, the
# background CC is task 5 and LD task 6. task_list, sampled while LD loads and links, sees both at
# once in some sample: how long LD takes is measured elsewhere, not here.
start both
cmd 'cd /SRC/T'
type_line 'run CC hello.c'
run_for 4
screen
type_line 'run CC -I INC util_with_long_name.HC'
run_for 3
screen
type_line 'run CC -o again.o hello.c &'
clocks "$CC_LOAD_TAIL_CLOCKS"
screen
type_line 'run LD -o HELLO hello.o util_with_long_name.o'
elapsed=0
while [ "$elapsed" -lt "$LD_START_CLOCKS" ]; do
    clocks "$OVERLAP_PROBE_CLOCKS"
    call task_list
    elapsed=$((elapsed + OVERLAP_PROBE_CLOCKS))
done
last_overlap_id=$((2000 + calls))
run_for 2
screen
run_for 6
cmd 'run ./HELLO'
cc_exit_id=$((2001 + calls))
call memory_read "{\"address\":$((tasks + 64 * 5)),\"count\":16}"
ld_exit_id=$((2001 + calls))
call memory_read "{\"address\":$((tasks + 64 * 6)),\"count\":16}"
finish

expect_lines 2 '/SRC/T> run CC hello.c' '/SRC/T>' "exit 0"
expect_lines 3 '/SRC/T> run CC -I INC util_with_long_name.HC' '/SRC/T>' "exit 0"
expect_lines 4 '/SRC/T> run CC -o again.o hello.c &' '/SRC/T>' "task 5 started"
expect_lines 5 '/SRC/T> run LD -o HELLO hello.o util_with_long_name.o' '/SRC/T>' "exit 0"
expect_lines 6 '/SRC/T> run ./HELLO' '/SRC/T>' "Hello from ./HELLO, linked on CONS-32" \
    "twice 6, argc 1" "exit 7"
jq -e -s --argjson last "$last_overlap_id" 'any(.[] | select(.id >= 2001 and .id <= $last);
    .result.structuredContent.tasks |
    any(.[]; .name == "CC" and .pages == 64) and any(.[]; .name == "LD" and .pages == 64))' "$out" \
    >/dev/null || fail "CC and LD did not overlap in the task table"
# An ended task's entry is free (state 0) and keeps its name and exit code (words 1, 3-6 and 9).
for call_id in "$cc_exit_id" "$ld_exit_id"; do
    jq -e -s --argjson id "$call_id" --argjson cc "$cc_exit_id" '
        def name: [.[] | (. % 256), ((. / 256 | floor) % 256), ((. / 65536 | floor) % 256),
            ((. / 16777216 | floor) % 256)] | map(select(. != 0)) | implode;
        map(select(.id == $id))[0].result.structuredContent.values |
        .[1] == 0 and (.[3:7] | name) == (if $id == $cc then "CC" else "LD" end) and .[9] == 0
    ' "$out" >/dev/null ||
        fail "a task did not end with exit 0: $(jq -s -c --argjson id "$call_id" 'map(select(.id == $id))' "$out")"
done

echo "pool: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
