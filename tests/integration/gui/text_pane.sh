#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: text_pane.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# Text panes and the cell renderer (system/gui/text_pane.HC, GUI plan G2 Task 2) on the real kernel
# through MCP. At boot the GUI has one full-area MAIN pane running /BIN/SHELL (ruling R6): a title
# strip on row 1 and a console of 128 x 43 cells on rows 2 to 44, which console_list finds as the
# GUI's console 3. In Friendly, /BIN/LS -1 /BIN typed into that console shows in the glyph map exactly
# as console_cells reads it, in the theme's textmap colours, with the cursor cell in the cursor
# colour and the first cell's pixels the Font RAM bitmap of C, whose left column shows the pane's
# border (Task 6), the title colour, through the clear pixels of the transparent edge cell. In
# Workstation, /BIN/TST/FLOOD
# floods the pane for 300 frames (Review Focus 1): afterwards the glyph map matches the console,
# whose last number line is FLOOD's last, and FLOOD's blue-on-black lines, white on white after
# the textmap, are drawn black on white by the contrast rule. FLOOD 300 1 prints a line a frame,
# so each draw finds a scroll of a row or two and turns the shadow (the path between no scroll and
# a whole new screen): in the full-area pane and in an 81 x 20 pane (BENCH=81x20), whose odd width
# starts every other row on a half word, the glyph map ends equal to the console, with 300 as the
# last number and the cursor's colour in one cell only, the cursor's.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
font=$(dirname "$0")/../../../assets/font8x16.txt
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-text-pane-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

FLOOD_CLOCKS=50000000 # about 190 frames; FLOOD floods for 300 (5 s, 80 M edges)
PACED_CLOCKS=100000000 # FLOOD 300 1: 300 frames, 80 M edges, and the prompt

# shellcheck source=tests/integration/gui/gui.sh
. "$(dirname "$0")/gui.sh"

PANE=3 # the GUI's second console, after the rescue SHELL's console 2

# pane_reads: queues glyph_read of the pane's 43 console rows in two halves, under the reply cap.
pane_reads() {
    call glyph_read '{"x":0,"y":2,"w":128,"h":21}'
    call glyph_read '{"x":0,"y":23,"w":128,"h":22}'
}

# glyphs N: the glyph map's lines of calls N and N + 1, a pane_reads pair, as one JSON array.
glyphs() {
    jq -c -s --argjson n "$1" '
        (map(select(.id == 2000 + $n))[0].result.structuredContent.lines) +
        (map(select(.id == 2001 + $n))[0].result.structuredContent.lines)
    ' "$out"
}

# cells N: the cell words of calls N and N + 1 as one array of rows.
cells() {
    jq -c -s --argjson n "$1" '
        (map(select(.id == 2000 + $n))[0].result.structuredContent.cells) +
        (map(select(.id == 2001 + $n))[0].result.structuredContent.cells)
    ' "$out"
}

# same N GLYPHS: console_cells call N's lines equal the glyph map's, GLYPHS from glyphs.
same() {
    result "$1" | jq -e --argjson glyphs "$2" '.lines == $glyphs' >/dev/null ||
        fail "the pane's glyphs differ from the console: $2 vs $(result "$1" | jq -c .lines)"
}

# the_pane N: console_list call N lists console 3 as a text console of 128 x 43 that the GUI, the
# owner of the rescue console 2, made.
the_pane() {
    result "$1" | jq -e --argjson id "$PANE" '
        (.consoles | map(select(.id == 2))[0].owner) as $gui |
        .consoles | map(select(.id == $id))[0] |
        .kind == "text" and .owner == $gui and .w == 128 and .h == 43
    ' >/dev/null || fail "console_list has no GUI pane console $PANE: $(result "$1")"
}

# glyph_bits CODE FG BG: the font's glyph CODE (two hex digits) as 16 rows of 8 RGB pixels.
glyph_bits() {
    awk -v code="$1" -v fg="$2" -v bg="$3" '
        $0 == code { on = 1; next }
        on && n < 16 {
            row = ""
            for (i = 1; i <= 8; i++) row = row (substr($0, i, 1) == "#" ? fg : bg)
            print row
            n++
        }' "$font"
}

# Friendly: LS in the pane, the colours, the cursor and the first cell's pixels.
start friendly
call console_list
call console_send "{\"id\":$PANE,\"text\":\"/BIN/LS -1 /BIN\\n\"}"
clocks "$STEP_CLOCKS"
call console_cells "{\"id\":$PANE}"
pane_reads
call console_list
call frame_read '{"x":0,"y":32,"w":8,"h":16}'
call console_cells '{"id":1}'
call glyph_read '{"x":0,"y":1,"w":128,"h":1}'
finish "$gui_img"

the_pane 1
has_line 8 "GUI open 0 $PANE /BIN/SHELL"
result 9 | jq -e '.lines == [" /BIN/SHELL"]' >/dev/null ||
    fail "pane title: $(result 9 | jq -c .lines)"
same 3 "$(glyphs 4)"
result 3 | jq -e '(.lines[0] | startswith("CONS-32 shell")) and
    (.lines | index("/> /BIN/LS -1 /BIN") != null) and (.lines | index("GUI") != null)' >/dev/null ||
    fail "the pane's console shows no listing: $(result 3 | jq -c .lines)"
# Friendly's textmap gives attribute 07 foreground 6 on background 1; the cursor cell is background
# 8, the cursor role, with the cell's background, 1, as its ink.
cursor=$(result 6 | jq -c --argjson id "$PANE" '
    .consoles | map(select(.id == $id))[0] | [.cursor_x, .cursor_y]')
cells 4 | jq -e --argjson at "$cursor" '
    def fg: (. / 4096 | floor) % 256;
    def bg: (. / 1048576 | floor) % 256;
    . as $rows |
    ($rows[$at[1]][$at[0]] | fg == 1 and bg == 8) and
    all(range(0; length) as $y | range(0; 128) as $x | select([$x, $y] != $at) | $rows[$y][$x];
        fg == 6 and bg == 1)
' >/dev/null || fail "pane colours or the cursor at $cursor are wrong"
glyph_bits 43 c2c3c7 1d2b53 | sed 's/^....../c2c3c7/' | jq -R -s -c 'split("\n") | map(select(. != ""))' >"$scratch/c.json"
result 7 | jq -e --slurpfile want "$scratch/c.json" '.rows == $want[0]' >/dev/null ||
    fail "the first cell is not the font's C: $(result 7 | jq -c .rows)"

# Workstation: FLOOD for 300 frames. Midway the pane shows its numbers; at the end the pane and
# the console agree and FLOOD's last number is the line before the prompt.
gui_disk work WORK
start work
call console_send "{\"id\":$PANE,\"text\":\"/BIN/TST/FLOOD 300\\n\"}"
clocks "$FLOOD_CLOCKS"
pane_reads
clocks "$FLOOD_CLOCKS"
clocks "$FLOOD_CLOCKS"
call console_cells "{\"id\":$PANE}"
pane_reads
call console_list
finish "$scratch/work.img"

the_pane 7
glyphs 2 | jq -e 'map(select(test("^[0-9]+$"))) | length > 20' >/dev/null ||
    fail "midway through FLOOD the pane shows no numbers: $(glyphs 2)"
same 4 "$(glyphs 5)"
result 4 | jq -e '
    (.lines | map(select(. != ""))) as $l |
    ($l[-1] | startswith("/>")) and ($l[-2] | test("^[0-9]+$")) and ($l[-2] | tonumber) > 43
' >/dev/null || fail "the pane does not end with FLOOD's last number: $(result 4 | jq -c .lines)"
# FLOOD's lines: attribute 01, foreground 15 on background 15 after Workstation's textmap, drawn
# black, palette 0, on white, palette 15.
cells 5 | jq -e --argjson lines "$(glyphs 5)" '
    def fg: (. / 4096 | floor) % 256;
    def bg: (. / 1048576 | floor) % 256;
    . as $rows |
    [range(0; length) | select($lines[.] | test("^[0-9]+$"))] as $numbers |
    ($numbers | length) > 20 and
    all($numbers[] as $y | $rows[$y][0]; fg == 0 and bg == 15)
' >/dev/null || fail "FLOOD's lines are not black on white in Workstation"
# paced_end N GLYPHS: console_cells call N, equal to GLYPHS, ends with 300 and the prompt.
paced_end() {
    same "$1" "$2"
    result "$1" | jq -e '(.lines | map(select(. != ""))) as $l | $l[-2:] == ["300", "/>"]' \
        >/dev/null ||
        fail "FLOOD 300 1 does not end with 300 and the prompt: $(result "$1" | jq -c .lines)"
}

# only_cursor CELLS CURSOR: in the rows of cell words CELLS, background 8, Friendly's cursor, is
# in the cell at CURSOR ([x, y]) and in no other, and every other cell, the last column's
# included, has background 1, Friendly's textmap for black.
only_cursor() {
    printf '%s' "$1" | jq -e --argjson at "$2" '
        def bg: (. / 1048576 | floor) % 256;
        [to_entries[] | .key as $y | .value | to_entries[] | select(.value | bg == 8) |
            [.key, $y]] == [$at] and all(.[][]; bg == 1 or bg == 8)
    ' >/dev/null || fail "the cursor colour is not only at $2, or a cell is off the pane's paper"
}

# cursor_of N: console 3's cursor as [x, y] in console_list call N.
cursor_of() {
    result "$1" | jq -c --argjson id "$PANE" '.consoles | map(select(.id == $id))[0] |
        [.cursor_x, .cursor_y]'
}

# A line a frame in the full-area pane (Friendly).
start paced
call console_send "{\"id\":$PANE,\"text\":\"/BIN/TST/FLOOD 300 1\\n\"}"
clocks "$PACED_CLOCKS"
call console_cells "{\"id\":$PANE}"
pane_reads
call console_list
finish "$gui_img"

paced_end 2 "$(glyphs 3)"
only_cursor "$(cells 3)" "$(cursor_of 5)"

# A line a frame in an 81 x 20 pane: its console is console 3 too, and its glyphs are the
# rectangle of 81 columns from (0, 2).
gui_disk odd FRIENDLY 81x20
start odd
call console_send "{\"id\":$PANE,\"text\":\"/BIN/TST/FLOOD 300 1\\n\"}"
clocks "$PACED_CLOCKS"
call console_cells "{\"id\":$PANE}"
call glyph_read '{"x":0,"y":2,"w":81,"h":20}'
call console_list
call glyph_read '{"x":81,"y":2,"w":1,"h":20}'
finish "$scratch/odd.img"

result 2 | jq -e '.w == 81 and .h == 20' >/dev/null ||
    fail "the odd pane's console: $(result 2 | jq -c '[.w, .h]')"
paced_end 2 "$(result 3 | jq -c .lines)"
only_cursor "$(result 3 | jq -c .cells)" "$(cursor_of 4)"
# Column 81, beside the pane, is desktop: blank transparent cells the pane never wrote.
result 5 | jq -e 'all(.cells[][]; . == 268435488)' >/dev/null ||
    fail "the odd pane wrote past its 81 columns: $(result 5 | jq -c .cells)"
echo "gui text pane: LS in the pane, colours, the cursor, the font, FLOOD and a line a frame passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
