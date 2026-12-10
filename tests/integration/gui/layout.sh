#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: layout.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# Frames, panes, focus and input routing (system/gui/layout.HC, route.HC, cmdline.HC and
# commands.HC, GUI plan G2 Task 3) on the real kernel through MCP. Everything is typed into
# console 1, the GUI's own (ruling R1), as the keyboard would deliver it:
# - the first frame: ls -1 /BIN reaches the MAIN pane's SHELL, console 3;
# - focus: F10 then split opens pane 1 (console 4) and focuses it, typing reaches it, and F11 moves
#   the focus back to pane 0;
# - while /BIN/TST/FLOOD floods pane 0, keys typed into pane 1 reach it (ruling R6);
# - dragging the divider from x = 512 to x = 640 resizes both consoles, and the EVENTS in each pane
#   gets a type-8 event with its new width; close then ends pane 1's SHELL and its EVENTS (R2);
# - frame TOOLS makes a second frame, F12 switches back, and the frame bar shows the shown frame
#   highlighted; a name that is no command shows not found: NAME on the command line;
# - repeated split stops with GUI split refused once a pane would be under 8 x 3 cells (Review
#   Focus 2);
# - close of a pane whose program has ended still ends the background task it started (R2a).
# route.sh tests Backspace and the pointer.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-layout-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

# shellcheck source=tests/integration/gui/gui.sh
. "$(dirname "$0")/gui.sh"

# shellcheck source=tests/integration/gui/events.sh
. "$(dirname "$0")/events.sh"

# console_size N ID W H: console_list call N lists console ID as W x H.
console_size() {
    result "$1" | jq -e --argjson id "$2" --argjson w "$3" --argjson h "$4" '
        .consoles | map(select(.id == $id))[0] | .w == $w and .h == $h
    ' >/dev/null || fail "console $2 is not $3 x $4: $(result "$1" | jq -c .consoles)"
}

# The first frame, focus, and typing into one pane while FLOOD floods the other.
start focus
type_gui "ls -1 /BIN"
clocks "$STEP_CLOCKS"
cells 3
first=$n
cmdline split
type_gui "ls /SYS"
clocks "$STEP_CLOCKS"
send 1 "$F11"
type_gui "ls /HOME"
clocks "$STEP_CLOCKS"
cells 3
pane0=$n
cells 4
pane1=$n
call console_send '{"id":3,"text":"/BIN/TST/FLOOD 300\n"}'
clocks "$STEP_CLOCKS"
send 1 "$F11"
type_gui "ls /DEMO"
# The shell takes the typed line within about 1.3M clocks, the later the more it shares with FLOOD.
# One snapshot of pane 1 per 500,000 clocks, up to 4M, and the first holding the line is `typed`.
polls=
for _ in 1 2 3 4 5 6 7 8; do
    clocks 500000
    cells 4
    polls="$polls $n"
done
cells 3
flooded=$n
cells 1
log=$n
finish "$gui_img"

result "$first" | jq -e '(.lines | index("/> ls -1 /BIN") != null) and (.lines | index("GUI") != null)' \
    >/dev/null || fail "ls -1 /BIN typed into console 1 did not reach the MAIN pane: $(result "$first")"
has_line "$log" 'GUI open 0 3 /BIN/SHELL'
has_line "$log" 'GUI open 1 4 /BIN/SHELL'
result "$log" | jq -e '.lines | map(select(startswith("GUI focus"))) ==
    ["GUI focus 0", "GUI focus 1", "GUI focus 0", "GUI focus 1"]' >/dev/null ||
    fail "focus changes: $(result "$log" | jq -c .lines)"
has_line "$pane1" '/> ls /SYS'
lacks_line "$pane1" '/> ls /HOME'
has_line "$pane0" '/> ls /HOME'
lacks_line "$pane0" '/> ls /SYS'
typed=${polls##* }
for poll in $polls; do
    if result "$poll" | jq -e '.lines | index("/> ls /DEMO") != null' >/dev/null; then
        typed=$poll
        break
    fi
done
has_line "$typed" '/> ls /DEMO'
result "$flooded" | jq -e '(.lines | map(select(. != "")))[-1] | test("^[0-9]+$")' >/dev/null ||
    fail "FLOOD is not still flooding pane 0: $(result "$flooded" | jq -c '.lines[-3:]')"

# Dragging the divider, then close.
start drag
cmdline split
call console_send '{"id":3,"text":"/BIN/TST/EVENTS\n"}'
call console_send '{"id":4,"text":"/BIN/TST/EVENTS\n"}'
clocks "$STEP_CLOCKS"
send 1 "$(motion 512 300)" "$LEFT_DOWN" "$(motion 576 300)" "$(motion 640 300)" "$LEFT_UP"
clocks "$STEP_CLOCKS"
call console_list
sizes=$calls
call glyph_read '{"x":0,"y":1,"w":128,"h":1}'
titles=$calls
call console_send '{"id":3,"text":"xy"}'
call console_send '{"id":4,"text":"xy"}'
clocks "$STEP_CLOCKS"
cells 3
left=$n
cells 4
right=$n
call console_send '{"id":4,"text":"/BIN/TST/EVENTS\n"}'
clocks "$STEP_CLOCKS"
cmdline close
call console_list
closed=$calls
call task_list
tasks=$calls
cells 1
log=$n
finish "$gui_img"

console_size "$sizes" 3 80 43
console_size "$sizes" 4 48 43
result "$titles" | jq -e '.lines[0] | test("^ /BIN/SHELL {70}/BIN/SHELL$")' >/dev/null ||
    fail "the titles are not at columns 0 and 80: $(result "$titles" | jq -c .lines)"
has_line "$left" 'EVENTS 08002b50 07000078 00000079'
has_line "$right" 'EVENTS 08002b30 07000078 00000079'
has_line "$log" 'GUI close 1'
result "$log" | jq -e '.lines | map(select(startswith("GUI focus")))[-1] == "GUI focus 0"' >/dev/null ||
    fail "the focus did not go back to pane 0: $(result "$log" | jq -c .lines)"
result "$closed" | jq -e '.consoles | map(select(.id == 4)) == []' >/dev/null ||
    fail "pane 1's console is still there: $(result "$closed" | jq -c .consoles)"
result "$tasks" | jq -e '[.. | objects | select(.name? // "" | test("EVENTS"))] == []' >/dev/null ||
    fail "pane 1's EVENTS outlived close: $(result "$tasks" | jq -c .)"
[ "$(result "$tasks" | jq '[.. | objects | select(.name? // "" | test("SHELL"))] | length')" -eq 2 ] ||
    fail "close should leave two SHELLs, the rescue and pane 0's: $(result "$tasks" | jq -c .)"

# Frames: TOOLS made, then F12 back to MAIN. Friendly's frame bar is in 16 x 16 cells (Task 6),
# its buttons an icon, " MAIN " from cell 1 and an icon, " TOOLS " from cell 9; the shown one is
# the icon colour (Friendly 7, fff1e8) behind icon_back (2, 7e2553) text, the other the reverse.
# The blank after each icon, cells 2 and 10, at pixels 32 and 160, is read.
start frames
cmdline "frame TOOLS"
call glyph_read '{"x":0,"y":0,"w":128,"h":1}'
bar=$calls
call frame_read '{"x":32,"y":0,"w":8,"h":16}'
main_in_tools=$calls
call frame_read '{"x":160,"y":0,"w":8,"h":16}'
tools_in_tools=$calls
send 1 "$F12"
clocks "$STEP_CLOCKS"
call frame_read '{"x":32,"y":0,"w":8,"h":16}'
main_in_main=$calls
call frame_read '{"x":160,"y":0,"w":8,"h":16}'
tools_in_main=$calls
type_gui "ls /SYS"
clocks "$STEP_CLOCKS"
cells 3
main=$n
cmdline nosuch
call glyph_read '{"x":0,"y":45,"w":128,"h":1}'
missing=$calls
cells 1
log=$n
finish "$gui_img"

result "$log" | jq -e '.lines | map(select(startswith("GUI frame"))) ==
    ["GUI frame MAIN", "GUI frame TOOLS", "GUI frame MAIN"]' >/dev/null ||
    fail "frame switches: $(result "$log" | jq -c .lines)"
has_line "$log" 'GUI open 1 4 /BIN/SHELL'
result "$bar" | jq -e '.lines == ["   MAIN    TOOLS"]' >/dev/null || fail "frame bar: $(result "$bar" | jq -c .lines)"
only "$main_in_tools" 6 7e2553
only "$tools_in_tools" 6 fff1e8
only "$main_in_main" 6 fff1e8
only "$tools_in_main" 6 7e2553
has_line "$main" '/> ls /SYS'
result "$missing" | jq -e '.lines == [" not found: nosuch"]' >/dev/null ||
    fail "command line: $(result "$missing" | jq -c .lines)"

# Review Focus 2: split until a half would be under 8 x 3 cells. From 128 x 44 cells, the new
# pane's sizes are 64 x 44, 64 x 22, 32 x 22, 32 x 11, 16 x 11, 16 x 6 and 8 x 6; an 8 x 6 pane
# would split into two of 8 x 3, whose consoles would be 8 x 2, so the eighth split is refused.
start refuse
for _ in 1 2 3 4 5 6 7 8; do
    cmdline split
done
call console_list
sizes=$calls
cells 1
log=$n
finish "$gui_img"

[ "$(result "$log" | jq '.lines | map(select(startswith("GUI open"))) | length')" -eq 8 ] ||
    fail "splits should open 7 panes after MAIN's: $(result "$log" | jq -c .lines)"
result "$log" | jq -e '.lines | map(select(. == "GUI split refused")) | length == 1' >/dev/null ||
    fail "no single GUI split refused: $(result "$log" | jq -c .lines)"
console_size "$sizes" 10 8 5
# R2a: pane 1's SHELL starts SPIN in the background and then ends, killed from inside by its own
# id. Ids are handed out in turn: GUI 2, the rescue SHELL 3, MAIN's SHELL 4, HOLD 5, so pane 1's
# SHELL is 6 and SPIN 7, which the first task_list confirms. Over a second later PaneCheck has
# seen SHELL end, and close must still end SPIN.
start orphan
cmdline split
call console_send '{"id":4,"text":"run /BIN/TST/SPIN &\n"}'
clocks "$STEP_CLOCKS"
call task_list
before=$calls
call console_send '{"id":4,"text":"kill 6\n"}'
clocks 20000000
call glyph_read '{"x":64,"y":1,"w":64,"h":1}'
title=$calls
cmdline close
call task_list
after=$calls
cells 1
log=$n
finish "$gui_img"

result "$before" | jq -e '(.tasks | map(select(.id == 6))[0].name | test("SHELL")) and
    (.tasks | map(select(.id == 7))[0].name | test("SPIN"))' >/dev/null ||
    fail "pane 1's SHELL is not task 6 with SPIN as 7: $(result "$before" | jq -c .tasks)"
result "$title" | jq -e '.lines[0] | test("done"; "i")' >/dev/null ||
    fail "pane 1's title does not show its SHELL ended: $(result "$title" | jq -c .lines)"
has_line "$log" 'GUI close 1'
lacks_line "$log" 'GUI close 1 orphans'
result "$after" | jq -e '[.tasks[] | select(.name | test("SPIN"))] == []' >/dev/null ||
    fail "SPIN outlived the close of its ended pane: $(result "$after" | jq -c .tasks)"

echo "gui layout: the first frame, focus, typing beside FLOOD, a divider drag, close, frames, split refused and orphans passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
