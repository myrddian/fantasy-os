#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: tools.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# The file tools in /BIN (system/tools, ADR 0015): LS, CP, MV, RM and MKDIR, run from the shell on
# the real kernel through MCP, on a scratch copy of the system disk that also holds /L, a
# directory with a 40-byte name and a mixed-case one, and /LST, the fixtures of the listing layout
# checks. Each command's output is checked as the lines that follow the last echo of
# "<prompt> <command>" on the screen.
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

# The size text of ls -l (system/tools/ls_size.HC), as awk functions.
LS_AWK='
function size_text(s,   v, u, w) {
    if (s < 1024) return s
    u = "K"; v = s
    if (int(s / 1024) >= 1024) { u = "M"; v = int(s / 1024) }
    w = int(v / 1024)
    if (w < 10) return w "." int((s % (u == "K" ? 1024 : 1048576)) * 10 / (u == "K" ? 1024 : 1048576)) u
    return w u
}'

# ls_rows PATH [-t]: one row per entry of PATH, tab-separated, in the order ls prints: directories
# first, then by name without regard to case or, with -t, newest stamp first. The columns are the
# plain name, the size text, the stamp and d or -.
ls_rows() {
    "$disk_tool" "$img" ls -l "$1" | awk -F '\t' -v by_time="${2:-}" "$LS_AWK"'
    { name = $1; dir = ($2 == "<DIR>"); sub("/$", "", name)
      printf "%d\t%d\t%s\t%s\t%s\t%s\t%s\n", (dir ? 0 : 1), (by_time == "-t" ? -$3 : 0), tolower(name), name,
          (dir ? "-" : size_text($2 + 0)), $3, (dir ? "d" : "-") }' |
        LC_ALL=C sort -t "$tab" -k1,1n -k2,2n -k3,3 -k4,4 | cut -f 4-
}

# ls_names PATH [-t]: the names as ls -1 prints them, a / after a directory's.
ls_names() {
    ls_rows "$@" | awk -F '\t' '{ print $1 ($4 == "d" ? "/" : "") }'
}

# ls_long PATH [-t]: the lines ls -l prints: kind, size text and stamp right-aligned, then the name.
ls_long() {
    ls_rows "$@" | awk -F '\t' '
    { name[NR] = $1; size[NR] = $2; stamp[NR] = $3; kind[NR] = $4
      if (length($2) > sw) sw = length($2)
      if (length($3) > tw) tw = length($3) }
    END { for (i = 1; i <= NR; i++)
              printf "%s %" sw "s  %" tw "s  %s\n", kind[i], size[i], stamp[i], name[i] }'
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
# /LST holds the listing fixtures. Z is put in this order, so its stamps rise in it: a directory,
# files of the sizes that mark the edges of the size text, and a directory.
"$disk_tool" "$img" mkdir /LST
"$disk_tool" "$img" mkdir /LST/Z
"$disk_tool" "$img" mkdir /LST/Z/art
for entry in Zed:5 B1M:1048576 apple:6 B10240:10240 B10239:10239 B1024:1024 B1023:1023; do
    head -c "${entry#*:}" /dev/zero >"$scratch/fixture"
    "$disk_tool" "$img" put "$scratch/fixture" "/LST/Z/${entry%%:*}"
done
"$disk_tool" "$img" mkdir /LST/Z/DOCS
"$disk_tool" "$img" mkdir /LST/E
"$disk_tool" "$img" mkdir /LST/R
head -c 1678335 /dev/zero >"$scratch/fixture"
"$disk_tool" "$img" put "$scratch/fixture" /LST/R/B1678335
# X: ten 6-byte names, a column width of 8, ten columns and a row of 78 characters. W: five
# 30-byte names, a column width of 32 and two columns. V: the 40-byte name.
"$disk_tool" "$img" mkdir /LST/X
"$disk_tool" "$img" mkdir /LST/W
"$disk_tool" "$img" mkdir /LST/V
head -c 6 /dev/zero >"$scratch/fixture"
for k in 1 2 3 4 5 6 7 8 9 10; do
    "$disk_tool" "$img" put "$scratch/fixture" "/LST/X/$(printf 'X%05d' "$k")"
done
head -c 30 /dev/zero >"$scratch/fixture"
wide=xxxxxxxxxxxxxxxxxxxxxxxxxxx
[ "${#wide}" -eq 27 ] || fail "the wide tail has ${#wide} bytes"
for k in 1 2 3 4 5; do
    "$disk_tool" "$img" put "$scratch/fixture" "/LST/W/W${k}_$wide"
done
"$disk_tool" "$img" put "$scratch/long.txt" "/LST/V/$long"

start tools
line 'run LS -l /BIN'
line 'run LS -1 /BIN'
line 'run LS -l /SYS/BOOT.CFG'
line 'run LS -1 /NOPE /SYS'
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
line 'ls -1 /'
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
line 'ls -1 /'
line 'run MKDIR /T'
line 'run CP /SYS/BOOT.CFG /T'
line 'run MV /T/BOOT.CFG /T/BOOT.CFG'
line 'run LS /T'
# The listing layout (steps 59 on). The screen is 80 columns.
line 'run LS /LST/Z'
line 'run LS -1 /LST/Z'
line 'run LS -1 -C /LST/Z'
line 'run LS -1 -t /LST/Z'
line 'LS /LST/Z | GREP B'
line 'run LS /LST/W'
line 'run LS /LST/V'
line 'run LS /LST/E'
line 'run LS /LST/X'
line 'LS /LST/Z > /T/LS.TXT'
line 'cat /T/LS.TXT'
line 'LS -C /LST/Z | GREP B'
line 'run LS -l /LST/Z'
line 'run LS -l -t /LST/Z'
line 'run LS /LST/Z/Zed /LST/Z/apple /LST/W /LST/E'
line 'run LS -l /LST/R'
finish "$img"

# ls -l: kind, size and stamp as cons32-disk shows them, in directory order. The sanity checks
# below read these rows; the expected listing is ls_long's.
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
ls_long /BIN >"$scratch/bin-long"
set --
while IFS= read -r entry; do
    set -- "$@" "$entry"
done <"$scratch/bin-long"
expect_lines 1 '/> run LS -l /BIN' '/>' "$@" "exit 0"
# shellcheck disable=SC2046
expect_lines 2 '/> run LS -1 /BIN' '/>' $(ls_names /BIN) "exit 0"
expect_lines 3 '/> run LS -l /SYS/BOOT.CFG' '/>' \
    "$("$disk_tool" "$img" ls -l /SYS | awk -F '\t' "$LS_AWK"'$1 == "BOOT.CFG" {
        printf "- %s  %s  /SYS/BOOT.CFG", size_text($2 + 0), $3 }')" \
    "exit 0"
# shellcheck disable=SC2046
expect_lines 4 '/> run LS -1 /NOPE /SYS' '/>' "error: cannot list '/NOPE': not found" "/SYS:" \
    $(ls_names /SYS) "exit 1"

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
expect 16 '/> run LS -l /T/BOOT.CFG' '(.[0] | test("^- 19  [0-9]+  /T/BOOT.CFG$")) and .[1] == "exit 0"'
expect_lines 17 '/> run CP /T/A /T/C' '/>' "error: cannot copy '/T/A': is a directory" "exit 1"

expect_lines 19 "/L> run CP $long /T/A/B" '/L>' "exit 0"
expect_lines 20 '/L> run CP mixed.txt MIXED.TXT' '/L>' \
    "error: cannot copy 'mixed.txt': same file as 'MIXED.TXT'" "exit 1"
expect_lines 21 "/L> run MV $long /T" '/L>' "exit 0"
expect 22 '/L> run LS -l /T/A/B' "(.[0] | test(\"^- 6  [0-9]+  $long\$\")) and .[1] == \"exit 0\""
expect 23 '/L> run LS -l' '(.[0] | test("^- 6  [0-9]+  Mixed.txt$")) and .[1] == "exit 0"'

expect_lines 24 '/L> run MV /T/BOOT.CFG /T/A' '/L>' "exit 0"
# Into its own directory, mv names the entry itself and is refused. A name that differs only in
# case renames it in place.
expect_lines 25 '/L> run MV /T/A/BOOT.CFG /T/A' '/L>' \
    "error: cannot move '/T/A/BOOT.CFG': same file as '/T/A/BOOT.CFG'" "exit 1"
expect_lines 26 '/L> run MV /T/A/BOOT.CFG /t/a/boot.cfg' '/L>' "exit 0"
expect_lines 27 '/L> run LS /T/A' '/L>' "B/        boot.cfg" "exit 0"

expect_lines 28 '/L> run RM /T/A' '/L>' "error: cannot remove '/T/A': directory not empty" "exit 1"
expect_lines 29 '/L> run RM /T/NOPE /T/A/BOOT.CFG' '/L>' "error: cannot remove '/T/NOPE': not found" "exit 1"
expect_lines 30 '/L> run LS /T/A' '/L>' "B/" "exit 0"
expect_lines 32 '/> run RM -r /T' '/>' "exit 0"
expect_lines 33 '/> ls -1 /' '/>' "B/" "BIN/" "DEMO/" "HOME/" "L/" "LISP/" "LST/" "MUSIC/" "SRC/" "SYS/" "WORK/" "README.TXT"

expect_lines 34 '/> run CP /X' '/>' "usage: cp SRC DST" "exit 1"
expect_lines 35 '/> run MV' '/>' "usage: mv SRC DST" "exit 1"
expect_lines 36 '/> run RM' '/>' "usage: rm [-r] PATH..." "exit 1"
expect_lines 37 '/> run MKDIR' '/>' "usage: mkdir [-p] PATH..." "exit 1"
expect_lines 38 '/> run LS -x' '/>' "usage: ls [-1Clt] [PATH...]" "exit 1"
expect_lines 39 '/> run RM -q /L' '/>' "usage: rm [-r] PATH..." "exit 1"

# Step 40 reads the screen as the copy starts and is not checked. The copy's exit and the listing
# after it are both on step 41's screen.
expect 41 '/> run CP /B/BIG.BIN /B/COPY.BIN' '.[0] == "exit 0"'
big_lines='(.[0] | test("^- 2.0M  +[0-9]+  BIG.BIN$")) and
    (.[1] | test("^- 2.0M  +[0-9]+  COPY.BIN$")) and .[2] == "exit 0"'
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
expect 49 '/> run LS -l /E/' '(.[0] | test("^d - +[0-9]+  A$")) and .[1] == "exit 0"'
expect_lines 50 '/> run MV /E/A/BOOT.CFG /E/' '/>' "exit 0"
expect_lines 51 '/> run MV /E/A/ /E/Z/' '/>' "exit 0"
expect_lines 52 '/> run LS /E/' '/>' "Z/        BOOT.CFG" "exit 0"
expect_lines 53 '/> run RM -r /E/' '/>' "exit 0"
expect_lines 54 '/> ls -1 /' '/>' "B/" "BIN/" "DEMO/" "HOME/" "L/" "LISP/" "LST/" "MUSIC/" "SRC/" "SYS/" "WORK/" "README.TXT"
# mv A A in the same case is refused and leaves the file as it was.
expect_lines 55 '/> run MKDIR /T' '/>' "exit 0" # /T was removed above
expect_lines 56 '/> run CP /SYS/BOOT.CFG /T' '/>' "exit 0"
expect_lines 57 '/> run MV /T/BOOT.CFG /T/BOOT.CFG' '/>' \
    "error: cannot move '/T/BOOT.CFG': same file as '/T/BOOT.CFG'" "exit 1"
expect_lines 58 '/> run LS /T' '/>' "BOOT.CFG" "exit 0"

# Columns on the console and one name per line into a pipe or a file. Directories come first, then
# files, by name without regard to case; the columns are 8 wide, the longest name and 2.
expect_lines 59 '/> run LS /LST/Z' '/>' \
    "art/    DOCS/   apple   B1023   B10239  B1024   B10240  B1M     Zed" "exit 0"
expect_lines 60 '/> run LS -1 /LST/Z' '/>' art/ DOCS/ apple B1023 B10239 B1024 B10240 B1M Zed "exit 0"
expect_lines 61 '/> run LS -1 -C /LST/Z' '/>' art/ DOCS/ apple B1023 B10239 B1024 B10240 B1M Zed "exit 0"
# -t keeps the directories first and puts the newest of each group first.
expect_lines 62 '/> run LS -1 -t /LST/Z' '/>' DOCS/ art/ B1023 B1024 B10239 B10240 apple B1M Zed "exit 0"
expect_lines 63 '/> LS /LST/Z | GREP B' '/>' B1023 B10239 B1024 B10240 B1M
# Five 30-byte names make 32-wide columns, two to a row, filled down.
expect_lines 64 '/> run LS /LST/W' '/>' "W1_$wide  W4_$wide" "W2_$wide  W5_$wide" "W3_$wide" "exit 0"
expect_lines 65 '/> run LS /LST/V' '/>' "$long" "exit 0"
expect_lines 66 '/> run LS /LST/E' '/>' "exit 0"
expect_lines 67 '/> run LS /LST/X' '/>' \
    "X00001  X00002  X00003  X00004  X00005  X00006  X00007  X00008  X00009  X00010" "exit 0"
expect_lines 68 '/> LS /LST/Z > /T/LS.TXT' '/>'
expect_lines 69 '/> cat /T/LS.TXT' '/>' art/ DOCS/ apple B1023 B10239 B1024 B10240 B1M Zed
expect_lines 70 '/> LS -C /LST/Z | GREP B' '/>' \
    "art/    DOCS/   apple   B1023   B10239  B1024   B10240  B1M     Zed"
# -l: the sizes show the edges of the size text, then the whole listing is checked, in both orders.
expect 71 '/> run LS -l /LST/Z' '[.[:9][] | capture("^[d-] +(?<size>[^ ]+)  +[0-9]+  ") | .size] ==
    ["-", "-", "6", "1023", "9.9K", "1.0K", "10K", "1.0M", "5"] and .[9] == "exit 0"'
ls_long /LST/Z >"$scratch/z-long"
set --
while IFS= read -r entry; do
    set -- "$@" "$entry"
done <"$scratch/z-long"
expect_lines 71 '/> run LS -l /LST/Z' '/>' "$@" "exit 0"
ls_long /LST/Z -t >"$scratch/z-long"
set --
while IFS= read -r entry; do
    set -- "$@" "$entry"
done <"$scratch/z-long"
expect_lines 72 '/> run LS -l -t /LST/Z' '/>' "$@" "exit 0"
# The files come first, as given, then each directory under its PATH: line, with a blank line
# between listings.
expect_lines 73 '/> run LS /LST/Z/Zed /LST/Z/apple /LST/W /LST/E' '/>' \
    "/LST/Z/apple  /LST/Z/Zed" "" "/LST/W:" "W1_$wide  W4_$wide" "W2_$wide  W5_$wide" "W3_$wide" \
    "" "/LST/E:" "exit 0"
# The tenth is the true one, rounded down: 1678335 bytes is 1.6M, not 1.5M.
expect 74 '/> run LS -l /LST/R' '(.[0] | test("^- 1.6M  [0-9]+  B1678335$")) and .[1] == "exit 0"'

echo "tools: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
