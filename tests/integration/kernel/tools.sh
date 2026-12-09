#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: tools.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# The file tools in /BIN (system/tools, ADR 0015): LS, CP, MV, RM and MKDIR, run from the shell on
# the real kernel through MCP, on a scratch copy of the system disk that also holds /L, a
# directory with a 40-byte name and a mixed-case one. Each command's output is checked as the
# lines that follow the last echo of "<prompt> <command>" on the screen.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"tools-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000 # one shell built-in, or loading and running one tool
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
    clocks "$STEP_CLOCKS"
    screen
}

long=Forty_Byte_Name_With_Mixed_Case_abcdefgh
[ "${#long}" -eq 40 ] || fail "the long name has ${#long} bytes"
printf 'forty\n' >"$scratch/long.txt"
printf 'mixed\n' >"$scratch/mixed.txt"
# 2 MiB, past the C library's first heap arena of 16 pages, so the heap must grow to copy it. The
# numbered lines never repeat, so a later check of its bytes cannot pass on a shifted copy.
seq 1 400000 | head -c 2097152 >"$scratch/big.bin"
[ "$(wc -c <"$scratch/big.bin")" -eq 2097152 ] || fail "big.bin is not 2 MiB"
img=$scratch/tools.img
cp "$system_img" "$img"
# Leave room for two full 2 MiB files by dropping unused test programs from this private disk.
"$disk_tool" "$img" ls /BIN/TST >"$scratch/test-programs"
tab=$(printf '\t')
while IFS="$tab" read -r entry remainder; do
    [ "$entry" = OUTPIPE ] || "$disk_tool" "$img" rm "/BIN/TST/$entry"
done <"$scratch/test-programs"
"$disk_tool" "$img" mkdir /L
"$disk_tool" "$img" put "$scratch/long.txt" "/L/$long"
"$disk_tool" "$img" put "$scratch/mixed.txt" /L/Mixed.txt
"$disk_tool" "$img" mkdir /B
"$disk_tool" "$img" put "$scratch/big.bin" /B/BIG.BIN

start tools
line 'run LS -l /BIN'
line 'run LS /BIN'
line 'run LS -l /SYS/BOOT.CFG'
line 'run LS /NOPE /SYS'
line 'run MKDIR -p /T/A/B'
line 'run MKDIR /T/A'
line 'run MKDIR -p /T/A'
line 'run CP /SYS/BOOT.CFG /T'
line 'cat /T/BOOT.CFG'
line 'run CP /T/BOOT.CFG /t/boot.cfg'
line 'run /BIN/TST/OUTPIPE'
line '/BIN/TST/OUTPIPE | GREP p'
line '/BIN/TST/OUTPIPE > /T/OUT.TXT'
line 'cat /T/OUT.TXT'
line 'run /BIN/TST/OUTPIPE self'
line 'run LS -l /T/BOOT.CFG'
line 'run CP /T/A /T/C'
line 'cd /L'
line "run CP $long /T/A/B"
line 'run CP mixed.txt MIXED.TXT'
line "run MV $long /T"
line 'run LS -l /T/A/B'
line 'run LS -l'
line 'run MV /T/BOOT.CFG /T/A'
line 'run MV /T/A/BOOT.CFG /T/A'
line 'run MV /T/A/BOOT.CFG /t/a/boot.cfg'
line 'run LS /T/A'
line 'run RM /T/A'
line 'run RM /T/NOPE /T/A/BOOT.CFG'
line 'run LS /T/A'
line 'cd /'
line 'run RM -r /T'
line 'ls /'
line 'run CP /X'
line 'run MV'
line 'run RM'
line 'run MKDIR'
line 'run LS -x'
line 'run RM -q /L'
line 'run CP /B/BIG.BIN /B/COPY.BIN'
for chunk in 1 2 3 4 5 6 7; do
    clocks 50000000 # run_until's most; the copy takes about 300,000,000 clocks
done
line 'run LS -l /B'
line 'run CP /B/BIG.BIN /B/BIG.BIN'
line 'run CP /B/BIG.BIN /B'
line 'run LS -l /B'
line 'run MKDIR -p /E/A/'
line 'run MKDIR /E/A/'
line 'run CP /SYS/BOOT.CFG /E/A/'
line 'run LS /E/A/'
line 'run LS -l /E/'
line 'run MV /E/A/BOOT.CFG /E/'
line 'run MV /E/A/ /E/Z/'
line 'run LS /E/'
line 'run RM -r /E/'
line 'ls /'
line 'run MKDIR /T'
line 'run CP /SYS/BOOT.CFG /T'
line 'run MV /T/BOOT.CFG /T/BOOT.CFG'
line 'run LS /T'
finish "$img"

# ls -l: kind, size and stamp as cons32-disk shows them, in directory order.
"$disk_tool" "$img" ls -l /BIN | awk -F '\t' '{
    name = $1; size = $2; kind = "-"
    if (size == "<DIR>") { sub("/$", "", name); size = 0; kind = "d" }
    printf "%s %10d %10d %s\n", kind, size, $3, name
}' >"$scratch/bin-l"
grep -q '^d          0 .* TST$' "$scratch/bin-l" || fail "no TST line: $(cat "$scratch/bin-l")"
[ "$(grep -c '^- ' "$scratch/bin-l")" -ge 10 ] || fail "too few programs: $(cat "$scratch/bin-l")"
# The programs' stamps rise in the order the Makefile installs them.
grep '^- ' "$scratch/bin-l" | awk '{ if (NR > 1 && $3 <= last) exit 1; last = $3 }' ||
    fail "stamps out of install order: $(cat "$scratch/bin-l")"
set --
while IFS= read -r entry; do
    set -- "$@" "$entry"
done <"$scratch/bin-l"
expect_lines 1 '/> run LS -l /BIN' '/>' "$@" "exit 0"
# shellcheck disable=SC2046
expect_lines 2 '/> run LS /BIN' '/>' $("$disk_tool" "$img" ls /BIN | cut -f 1) "exit 0"
expect_lines 3 '/> run LS -l /SYS/BOOT.CFG' '/>' \
    "$("$disk_tool" "$img" ls -l /SYS | awk -F '\t' '$1 == "BOOT.CFG" { printf "- %10d %10d /SYS/BOOT.CFG", $2, $3 }')" \
    "exit 0"
# shellcheck disable=SC2046
expect_lines 4 '/> run LS /NOPE /SYS' '/>' "error: cannot list '/NOPE': not found" "/SYS:" \
    $("$disk_tool" "$img" ls /SYS | cut -f 1) "exit 1"

expect_lines 5 '/> run MKDIR -p /T/A/B' '/>' "exit 0"
expect_lines 6 '/> run MKDIR /T/A' '/>' "error: cannot make '/T/A': already exists" "exit 1"
expect_lines 7 '/> run MKDIR -p /T/A' '/>' "exit 0"

expect_lines 8 '/> run CP /SYS/BOOT.CFG /T' '/>' "exit 0"
expect_lines 9 '/> cat /T/BOOT.CFG' '/>' "$(cat "$(dirname "$0")/../../../system/BOOT.CFG")"
expect_lines 10 '/> run CP /T/BOOT.CFG /t/boot.cfg' '/>' \
    "error: cannot copy '/T/BOOT.CFG': same file as '/t/boot.cfg'" "exit 1"
expect_lines 11 '/> run /BIN/TST/OUTPIPE' '/>' "console" "exit 0"
expect_lines 12 '/> /BIN/TST/OUTPIPE | GREP p' '/>' "pipe"
expect_lines 13 '/> /BIN/TST/OUTPIPE > /T/OUT.TXT' '/>'
expect_lines 14 '/> cat /T/OUT.TXT' '/>' "pipe"
expect_lines 15 '/> run /BIN/TST/OUTPIPE self' '/>' "self 1 0" "exit 0"
expect 16 '/> run LS -l /T/BOOT.CFG' '(.[0] | test("^-         19 +[0-9]+ /T/BOOT.CFG$")) and .[1] == "exit 0"'
expect_lines 17 '/> run CP /T/A /T/C' '/>' "error: cannot copy '/T/A': is a directory" "exit 1"

expect_lines 19 "/L> run CP $long /T/A/B" '/L>' "exit 0"
expect_lines 20 '/L> run CP mixed.txt MIXED.TXT' '/L>' \
    "error: cannot copy 'mixed.txt': same file as 'MIXED.TXT'" "exit 1"
expect_lines 21 "/L> run MV $long /T" '/L>' "exit 0"
expect 22 '/L> run LS -l /T/A/B' "(.[0] | test(\"^-          6 +[0-9]+ $long\$\")) and .[1] == \"exit 0\""
expect 23 '/L> run LS -l' '(.[0] | test("^-          6 +[0-9]+ Mixed.txt$")) and .[1] == "exit 0"'

expect_lines 24 '/L> run MV /T/BOOT.CFG /T/A' '/L>' "exit 0"
# Into its own directory, mv names the entry itself and is refused. A name that differs only in
# case renames it in place.
expect_lines 25 '/L> run MV /T/A/BOOT.CFG /T/A' '/L>' \
    "error: cannot move '/T/A/BOOT.CFG': same file as '/T/A/BOOT.CFG'" "exit 1"
expect_lines 26 '/L> run MV /T/A/BOOT.CFG /t/a/boot.cfg' '/L>' "exit 0"
expect_lines 27 '/L> run LS /T/A' '/L>' "B/" "boot.cfg" "exit 0"

expect_lines 28 '/L> run RM /T/A' '/L>' "error: cannot remove '/T/A': directory not empty" "exit 1"
expect_lines 29 '/L> run RM /T/NOPE /T/A/BOOT.CFG' '/L>' "error: cannot remove '/T/NOPE': not found" "exit 1"
expect_lines 30 '/L> run LS /T/A' '/L>' "B/" "exit 0"
expect_lines 32 '/> run RM -r /T' '/>' "exit 0"
expect_lines 33 '/> ls /' '/>' "BIN/" "DEMO/" "MUSIC/" "LISP/" "README.TXT" "SYS/" "SRC/" "HOME/" "WORK/" "L/" "B/"

expect_lines 34 '/> run CP /X' '/>' "usage: cp SRC DST" "exit 1"
expect_lines 35 '/> run MV' '/>' "usage: mv SRC DST" "exit 1"
expect_lines 36 '/> run RM' '/>' "usage: rm [-r] PATH..." "exit 1"
expect_lines 37 '/> run MKDIR' '/>' "usage: mkdir [-p] PATH..." "exit 1"
expect_lines 38 '/> run LS -x' '/>' "usage: ls [-l] [PATH...]" "exit 1"
expect_lines 39 '/> run RM -q /L' '/>' "usage: rm [-r] PATH..." "exit 1"

# Step 35 reads the screen as the copy starts and is not checked. The copy's exit and the listing
# after it are both on step 36's screen.
expect 41 '/> run CP /B/BIG.BIN /B/COPY.BIN' '.[0] == "exit 0"'
big_lines='(.[0] | test("^-    2097152 +[0-9]+ BIG.BIN$")) and
    (.[1] | test("^-    2097152 +[0-9]+ COPY.BIN$")) and .[2] == "exit 0"'
expect 41 '/> run LS -l /B' "$big_lines"
# cp A A in the same case, and cp A into A's own directory, are refused before anything is read
# or written.
expect_lines 42 '/> run CP /B/BIG.BIN /B/BIG.BIN' '/>' \
    "error: cannot copy '/B/BIG.BIN': same file as '/B/BIG.BIN'" "exit 1"
expect_lines 43 '/> run CP /B/BIG.BIN /B' '/>' \
    "error: cannot copy '/B/BIG.BIN': same file as '/B/BIG.BIN'" "exit 1"
expect 44 '/> run LS -l /B' "$big_lines"

# A trailing / on an operand is dropped, as is the case of mkdir -p, which made /E/A and then
# failed on the prefix "/E/A/". It stays a directory path: /E/A/ names the directory.
expect_lines 45 '/> run MKDIR -p /E/A/' '/>' "exit 0"
expect_lines 46 '/> run MKDIR /E/A/' '/>' "error: cannot make '/E/A': already exists" "exit 1"
expect_lines 47 '/> run CP /SYS/BOOT.CFG /E/A/' '/>' "exit 0"
expect_lines 48 '/> run LS /E/A/' '/>' "BOOT.CFG" "exit 0"
expect 49 '/> run LS -l /E/' '(.[0] | test("^d          0 +[0-9]+ A$")) and .[1] == "exit 0"'
expect_lines 50 '/> run MV /E/A/BOOT.CFG /E/' '/>' "exit 0"
expect_lines 51 '/> run MV /E/A/ /E/Z/' '/>' "exit 0"
expect_lines 52 '/> run LS /E/' '/>' "BOOT.CFG" "Z/" "exit 0"
expect_lines 53 '/> run RM -r /E/' '/>' "exit 0"
expect_lines 54 '/> ls /' '/>' "BIN/" "DEMO/" "MUSIC/" "LISP/" "README.TXT" "SYS/" "SRC/" "HOME/" "WORK/" "L/" "B/"
# mv A A in the same case is refused and leaves the file as it was.
expect_lines 55 '/> run MKDIR /T' '/>' "exit 0" # /T was removed above
expect_lines 56 '/> run CP /SYS/BOOT.CFG /T' '/>' "exit 0"
expect_lines 57 '/> run MV /T/BOOT.CFG /T/BOOT.CFG' '/>' \
    "error: cannot move '/T/BOOT.CFG': same file as '/T/BOOT.CFG'" "exit 1"
expect_lines 58 '/> run LS /T' '/>' "BOOT.CFG" "exit 0"

echo "tools: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
