#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: tools_more.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# The pager /BIN/MORE (system/tools, ADR 0015), run from the shell on the real kernel through MCP,
# on a scratch copy of the system disk that holds files in /D: 100 numbered lines with "needle" on
# lines 40 and 75, an empty file, a short one and one with a 100-column line. Each step sends keys
# and reads the whole screen: rows 0 to 28 are the page and row 29 the status line.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"tools-more-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000 # loading MORE and drawing its first page
KEY_CLOCKS=4000000   # MORE taking one key and drawing the page again
ESCAPE=$((0x01000000 | 0x10000 | 41)) # a press of Escape (SDL scancode 41), a key event

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# key TEXT: types TEXT (a JSON string body), runs and reads the screen.
key() {
    keys "$1"
    clocks "$KEY_CLOCKS"
    screen
}

seq 1 100 | awk '{ print "line " $0 ($0 == 40 || $0 == 75 ? " needle" : "") }' >"$scratch/lines.txt"
: >"$scratch/empty.txt"
printf 'one\ntwo\nthree\n' >"$scratch/short.txt"
wide=$(seq 0 9 | awk '{ printf "%s", substr($0 "123456789", 1, 10) }')
[ "${#wide}" -eq 100 ] || fail "the wide line has ${#wide} bytes"
printf '%s\nafter' "$wide" >"$scratch/wide.txt" # no newline after the last line
img=$scratch/more.img
cp "$system_img" "$img"
"$disk_tool" "$img" mkdir /D
"$disk_tool" "$img" put "$scratch/lines.txt" /D/LINES.TXT
"$disk_tool" "$img" put "$scratch/empty.txt" /D/EMPTY.TXT
"$disk_tool" "$img" put "$scratch/short.txt" /D/SHORT.TXT
"$disk_tool" "$img" put "$scratch/wide.txt" /D/WIDE.TXT

start more
cmd 'run MORE /D/LINES.TXT'
key ' '
key 'b'
key 'b'
key '\n'
key '/needle\n'
key 'n'
key '/zzz\n'
key 'x'
key '/line 9'
key '\b\b'
push "$ESCAPE"
clocks "$KEY_CLOCKS"
screen
key 'q'
cmd 'run MORE /D/EMPTY.TXT'
key 'n'
key 'q'
cmd 'run MORE /D/SHORT.TXT'
key ' '
key 'q'
cmd 'run MORE /D/WIDE.TXT'
key 'q'
cmd 'run MORE'
cmd 'run MORE /D/NOPE'
cmd 'run MORE -x /D/LINES.TXT'
cmd 'run MORE /D'
cmd 'run MORE /D/SHORT.TXT'
push $((0x07000000 | 3)) # Ctrl-C, character event U+0003
clocks "$KEY_CLOCKS"
screen
finish "$img"

# page STEP STATUS ROW...: step STEP's screen holds the ROWs from the top, blank rows after them
# and the status line STATUS on row 29.
page() {
    page_step=$1
    page_status=$2
    shift 2
    jq -e -s --argjson n "$page_step" --arg status "$page_status" '
        (map(select(.id == 1000 + $n))[0].result.structuredContent.lines) as $lines |
        ($ARGS.positional | length) as $k |
        ($lines | length) == 30 and $lines[0:$k] == $ARGS.positional and
        all($lines[$k:29][]; . == "") and $lines[29] == $status
    ' "$out" --args "$@" >/dev/null ||
        fail "step $page_step: $(jq -s -c "map(select(.id == 1000 + $page_step))[0].result.structuredContent.lines" "$out")"
}

# lines STEP FIRST LAST STATUS: step STEP's page holds lines FIRST to LAST of lines.txt.
lines() {
    lines_step=$1
    sed -n "$2,$3p" "$scratch/lines.txt" >"$scratch/page"
    lines_status=$4
    set --
    while IFS= read -r lines_text; do
        set -- "$@" "$lines_text"
    done <"$scratch/page"
    page "$lines_step" "$lines_status" "$@"
}

# quit STEP: after q, the screen was cleared, so the shell's exit line and prompt are at the top.
quit() {
    jq -e -s --argjson n "$1" '
        (map(select(.id == 1000 + $n))[0].result.structuredContent.lines) as $lines |
        $lines[0:2] == ["exit 0", "/>"] and all($lines[2:][]; . == "")
    ' "$out" >/dev/null ||
        fail "step $1: $(jq -s -c "map(select(.id == 1000 + $1))[0].result.structuredContent.lines" "$out")"
}

name=/D/LINES.TXT
lines 1 1 29 "$name  29/100"
lines 2 30 58 "$name  58/100"
lines 3 1 29 "$name  29/100"
lines 4 1 29 "$name  29/100" # b on the first page stays there
lines 5 2 30 "$name  30/100"
lines 6 40 68 "$name  68/100" # the search starts at line 3, after the top
lines 7 75 100 "$name  100/100 (END)"
lines 8 75 100 "not found"
lines 9 75 100 "$name  100/100 (END)" # any key clears the message
lines 10 75 100 "/line 9"
lines 11 75 100 "/line"
lines 12 75 100 "$name  100/100 (END)" # Escape leaves the search
quit 13
page 14 "/D/EMPTY.TXT  0/0 (END)"
page 15 "/D/EMPTY.TXT  0/0 (END)" # n before any search does nothing
quit 16
page 17 "/D/SHORT.TXT  3/3 (END)" one two three
page 18 "/D/SHORT.TXT  3/3 (END)" one two three # space at the end stays there
quit 19
page 20 "/D/WIDE.TXT  2/2 (END)" "$(printf '%s' "$wide" | cut -c 1-80)" \
    "$(printf '%s' "$wide" | cut -c 81-100)" after
quit 21
expect_lines 22 '/> run MORE' '/>' "usage: more FILE" "exit 1"
expect_lines 23 '/> run MORE /D/NOPE' '/>' "error: cannot read '/D/NOPE': not found" "exit 1"
expect_lines 24 '/> run MORE -x /D/LINES.TXT' '/>' "usage: more FILE" "exit 1"
expect_lines 25 '/> run MORE /D' '/>' "error: cannot read '/D': not valid here" "exit 1"

page 26 "/D/SHORT.TXT  3/3 (END)" one two three
quit 27 # Ctrl-C quits like q

echo "tools_more: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
