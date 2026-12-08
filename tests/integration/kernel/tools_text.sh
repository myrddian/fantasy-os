#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: tools_text.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# The text tools in /BIN (system/tools, ADR 0015): HEXDUMP and GREP, run from the shell on the real
# kernel through MCP, on a scratch disk with the installed tools, small files in /D and a 2 MiB
# file in /B. Each command's output is checked as the lines that follow the last echo of
# "<prompt> <command>" on the screen. HEXDUMP's output on the big file is compared with a dump the
# host makes from the same bytes, and GREP's with the host's grep.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"tools-text-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=24000000 # load the ELF inspector and finish one short tool command
PIECE_CLOCKS=500000  # the shell taking one piece of a long line

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# line TEXT: types TEXT in pieces that fit the input FIFO's 32 entries, then Enter, runs and reads
# the screen.
line() {
    printf '%s\n' "$1" | fold -w 24 >"$scratch/pieces"
    while IFS= read -r piece; do
        keys "$piece"
        clocks "$PIECE_CLOCKS"
    done <"$scratch/pieces"
    keys '\n'
    clocks "${2:-$STEP_CLOCKS}"
    screen
}

# host_dump FILE OFFSET COUNT: the dump the spec describes, made by awk from od's decimal bytes.
host_dump() {
    tail -c "+$(($2 + 1))" "$1" | head -c "$3" | od -An -v -tu1 | awk -v base="$2" '
        NF == 0 { next }
        { printf "%08x  ", base + 16 * n++
          for (i = 1; i <= 16; i++) {
              if (i == 9) printf " "
              if (i <= NF) printf "%02x ", $i; else printf "   "
          }
          printf " |"
          for (i = 1; i <= NF; i++) printf "%c", ($i >= 32 && $i <= 126) ? $i : 46
          print "|" }'
}

printf 'Hello, CONS-32!\n\001\177\377\n' >"$scratch/twenty.bin"
[ "$(wc -c <"$scratch/twenty.bin")" -eq 20 ] || fail "twenty.bin is not 20 bytes"
printf 'The KERNEL boots\na plain line\nkernel panic test\nKernel again\n' >"$scratch/notes.txt"
printf 'first\n\000 NUL line\nKERNEL after NUL\nlast' >"$scratch/nul.bin" # a NUL inside line 2
printf 'no match here\nKERNEL two' >"$scratch/other.txt" # no newline after the last line
# 2 MiB, past the C library's first heap arena, with lines that never repeat.
seq 1 400000 | head -c 2097152 >"$scratch/big.bin"
[ "$(wc -c <"$scratch/big.bin")" -eq 2097152 ] || fail "big.bin is not 2 MiB"
img=$scratch/tools.img
# Keep the full 2 MiB fixture independent of unrelated programs and demos on the system disk.
"$disk_tool" "$img" format
"$disk_tool" "$img" mkdir /BIN
"$disk_tool" "$img" mkdir /SYS
"$disk_tool" "$system_img" get /SYS/BOOT.CFG "$scratch/BOOT.CFG"
"$disk_tool" "$img" put "$scratch/BOOT.CFG" /SYS/BOOT.CFG
for program in SHELL HEXDUMP GREP; do
    "$disk_tool" "$system_img" get "/BIN/$program" "$scratch/$program"
    "$disk_tool" "$img" put "$scratch/$program" "/BIN/$program"
done
"$disk_tool" "$img" mkdir /D
"$disk_tool" "$img" put "$scratch/twenty.bin" /D/TWENTY.BIN
"$disk_tool" "$img" put "$scratch/notes.txt" /D/NOTES.TXT
"$disk_tool" "$img" put "$scratch/other.txt" /D/OTHER.TXT
"$disk_tool" "$img" put "$scratch/nul.bin" /D/NUL.BIN
"$disk_tool" "$img" mkdir /B
"$disk_tool" "$img" put "$scratch/big.bin" /B/BIG.BIN

# The big file's dumps, compared with the host's. 4093 starts off a line, 1048583 starts off a line
# deep in the file and 0x1FFFF0 asks for 32 bytes where 16 remain. The 4200 bytes from 4000 take
# two of HEXDUMP's 4096-byte pieces; the screen holds only the last 20 lines, which cross the
# join (line 256).
host_dump "$scratch/big.bin" 4093 8 >"$scratch/d1"
host_dump "$scratch/big.bin" 1048583 40 >"$scratch/d2"
host_dump "$scratch/big.bin" 2097136 16 >"$scratch/d3"
host_dump "$scratch/big.bin" 4000 4200 | tail -n 20 >"$scratch/d5"
host_dump "$scratch/twenty.bin" 0 20 >"$scratch/d0"
host_dump "$scratch/twenty.bin" 16 4 >"$scratch/d4"
[ "$(wc -l <"$scratch/d0")" -eq 2 ] || fail "host dump of twenty.bin is not two lines"
[ "$(sed -n 1p "$scratch/d0" | wc -c)" -eq 79 ] || fail "host dump line 1 is not 78 columns"

start text
line 'run HEXDUMP /D/TWENTY.BIN'
line 'run HEXDUMP -s 0x10 -n 4 /D/TWENTY.BIN'
line 'run HEXDUMP -s 16 -n 0x4 /D/TWENTY.BIN'
line 'run HEXDUMP -s 99 /D/TWENTY.BIN'
line 'run HEXDUMP /D/NOPE'
line 'run HEXDUMP'
line 'run HEXDUMP -s'
line 'run HEXDUMP -n abc /D/TWENTY.BIN'
line 'run HEXDUMP -x /D/TWENTY.BIN'
line 'run HEXDUMP -s 4093 -n 8 /B/BIG.BIN'
line 'run HEXDUMP -s 1048583 -n 40 /B/BIG.BIN'
line 'run HEXDUMP -s 0x1FFFF0 -n 32 /B/BIG.BIN'

line 'run GREP -n KERNEL /D/NOTES.TXT'
line 'run GREP -i KERNEL /D/NOTES.TXT'
line 'run GREP -in kernel /D/NOTES.TXT'
line 'run GREP -v KERNEL /D/NOTES.TXT'
line 'run GREP -vn -i KERNEL /D/NOTES.TXT'
line 'run GREP KERNEL /D/NOTES.TXT /D/OTHER.TXT'
line 'run GREP -n KERNEL /D/OTHER.TXT /D/NOTES.TXT'
line 'run GREP ZZZ /D/NOTES.TXT'
line 'run GREP KERNEL /D/NOPE'
line 'run GREP KERNEL /D/NOPE /D/NOTES.TXT'
line 'run GREP ZZZ /D/NOTES.TXT /D/NOPE'
line 'run GREP KERNEL'
line 'run GREP -x KERNEL /D/NOTES.TXT'
line 'run GREP -- -x /D/NOTES.TXT'
line 'run GREP -n NUL /D/NUL.BIN'
line 'run GREP KERNEL /D/NUL.BIN'
line 'run GREP -n 315465 /B/BIG.BIN'
for chunk in 1 2 3 4 5 6 7 8 9 10 11 12; do
    clocks 50000000 # the search of 2 MiB takes between 400,000,000 and 500,000,000 clocks, 600,000,000 allowed
done
screen
line 'run HEXDUMP -s 4000 -n 4200 /B/BIG.BIN'
for chunk in 1 2 3; do
    clocks 50000000 # 263 lines scroll past, at about 3 lines per million clocks
done
screen
finish "$img"

# expect_dump STEP LINE FILE: the lines after LINE are FILE's lines, then "exit 0" and the prompt.
expect_dump() {
    dump_step=$1
    dump_line=$2
    dump_file=$3
    set --
    while IFS= read -r dump_text; do
        set -- "$@" "$dump_text"
    done <"$scratch/$dump_file"
    expect_lines "$dump_step" "$dump_line" '/>' "$@" "exit 0"
}

expect_dump 1 '/> run HEXDUMP /D/TWENTY.BIN' d0
expect_dump 2 '/> run HEXDUMP -s 0x10 -n 4 /D/TWENTY.BIN' d4
expect_dump 3 '/> run HEXDUMP -s 16 -n 0x4 /D/TWENTY.BIN' d4
expect_lines 4 '/> run HEXDUMP -s 99 /D/TWENTY.BIN' '/>' "exit 0"
expect_lines 5 '/> run HEXDUMP /D/NOPE' '/>' "error: cannot read '/D/NOPE': not found" "exit 1"
usage="usage: hexdump [-r] [-s OFFSET] [-n COUNT] FILE"
expect_lines 6 '/> run HEXDUMP' '/>' "$usage" "exit 1"
expect_lines 7 '/> run HEXDUMP -s' '/>' "$usage" "exit 1"
expect_lines 8 '/> run HEXDUMP -n abc /D/TWENTY.BIN' '/>' "$usage" "exit 1"
expect_lines 9 '/> run HEXDUMP -x /D/TWENTY.BIN' '/>' "$usage" "exit 1"
expect_dump 10 '/> run HEXDUMP -s 4093 -n 8 /B/BIG.BIN' d1
expect_dump 11 '/> run HEXDUMP -s 1048583 -n 40 /B/BIG.BIN' d2
expect_dump 12 '/> run HEXDUMP -s 0x1FFFF0 -n 32 /B/BIG.BIN' d3

expect_lines 13 '/> run GREP -n KERNEL /D/NOTES.TXT' '/>' "1:The KERNEL boots" "exit 0"
expect_lines 14 '/> run GREP -i KERNEL /D/NOTES.TXT' '/>' "The KERNEL boots" "kernel panic test" \
    "Kernel again" "exit 0"
expect_lines 15 '/> run GREP -in kernel /D/NOTES.TXT' '/>' "1:The KERNEL boots" "3:kernel panic test" \
    "4:Kernel again" "exit 0"
expect_lines 16 '/> run GREP -v KERNEL /D/NOTES.TXT' '/>' "a plain line" "kernel panic test" \
    "Kernel again" "exit 0"
expect_lines 17 '/> run GREP -vn -i KERNEL /D/NOTES.TXT' '/>' "2:a plain line" "exit 0"
expect_lines 18 '/> run GREP KERNEL /D/NOTES.TXT /D/OTHER.TXT' '/>' \
    "/D/NOTES.TXT:The KERNEL boots" "/D/OTHER.TXT:KERNEL two" "exit 0"
expect_lines 19 '/> run GREP -n KERNEL /D/OTHER.TXT /D/NOTES.TXT' '/>' \
    "/D/OTHER.TXT:2:KERNEL two" "/D/NOTES.TXT:1:The KERNEL boots" "exit 0"
expect_lines 20 '/> run GREP ZZZ /D/NOTES.TXT' '/>' "exit 1"
expect_lines 21 '/> run GREP KERNEL /D/NOPE' '/>' "error: cannot read '/D/NOPE': not found" "exit 2"
expect_lines 22 '/> run GREP KERNEL /D/NOPE /D/NOTES.TXT' '/>' "error: cannot read '/D/NOPE': not found" \
    "/D/NOTES.TXT:The KERNEL boots" "exit 2"
expect_lines 23 '/> run GREP ZZZ /D/NOTES.TXT /D/NOPE' '/>' "error: cannot read '/D/NOPE': not found" "exit 2"
usage="usage: grep [-i] [-n] [-v] [-r] PATTERN PATH..."
expect_lines 24 '/> run GREP KERNEL' '/>' "$usage" "exit 2"
expect_lines 25 '/> run GREP -x KERNEL /D/NOTES.TXT' '/>' "$usage" "exit 2"
expect_lines 26 '/> run GREP -- -x /D/NOTES.TXT' '/>' "exit 1"
host_grep=$(grep -nF 315465 "$scratch/big.bin")
[ -n "$host_grep" ] || fail "the host's grep found nothing in big.bin"
expect_lines 27 '/> run GREP -n NUL /D/NUL.BIN' '/>' "2: NUL line" "3:KERNEL after NUL" "exit 0"
expect_lines 28 '/> run GREP KERNEL /D/NUL.BIN' '/>' "KERNEL after NUL" "exit 0"
# Step 29 reads the screen as the search starts and is not checked; step 30 holds the result.
expect_lines 30 '/> run GREP -n 315465 /B/BIG.BIN' '/>' "$host_grep" "exit 0"

# Step 32: 263 lines scroll past, so only the last 20 are on the screen, then "exit 0".
set --
while IFS= read -r dump_text; do
    set -- "$@" "$dump_text"
done <"$scratch/d5"
jq -e -s --argjson n 32 '
    (map(select(.id == 1000 + $n))[0].result.structuredContent.lines) as $lines |
    ($lines | indices("exit 0") | last) as $i |
    $i != null and $lines[$i - 20:$i] == $ARGS.positional and $lines[$i + 1] == "/>"
' "$out" --args "$@" >/dev/null ||
    fail "step 32: $(jq -s -c "map(select(.id == 1032))[0].result.structuredContent.lines" "$out")"

echo "tools_text: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
