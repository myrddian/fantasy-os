#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: route.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# The command line's Backspace and the pointer's routing (system/gui/route.HC and cmdline.HC, GUI
# plan G2 Task 3) on the real kernel through MCP: splitx, Backspace and Return runs split; a left
# click in a pane focuses it and typing reaches it; a click on a frame-bar button shows that
# frame; and a click on the command line focuses it, so a command typed without F10 runs.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-route-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

# shellcheck source=tests/integration/gui/gui.sh
. "$(dirname "$0")/gui.sh"
# shellcheck source=tests/integration/gui/events.sh
. "$(dirname "$0")/events.sh"

# Backspace, then the pointer. splitx, Backspace and Return is split. A click in pane 0 focuses
# it and typing reaches it; a click on MAIN's frame-bar button (column 3) shows MAIN; a click on
# the command line (row 45) focuses it, so frame X typed without F10 runs.
start pointer
call console_send "{\"id\":1,\"events\":[$F10,$(chars splitx),117440520,117440522]}"
clocks "$STEP_CLOCKS"
call glyph_read '{"x":0,"y":45,"w":128,"h":1}'
edited=$calls
send 1 "$(motion 100 300)" "$LEFT_DOWN" "$LEFT_UP"
type_gui "ls /SYS"
clocks "$STEP_CLOCKS"
cells 3
clicked=$n
cmdline "frame TOOLS"
send 1 "$(motion 24 8)" "$LEFT_DOWN" "$LEFT_UP"
clocks "$STEP_CLOCKS"
send 1 "$(motion 40 728)" "$LEFT_DOWN" "$LEFT_UP"
call console_send "{\"id\":1,\"events\":[$(chars "frame X"),117440522]}"
clocks "$STEP_CLOCKS"
cells 1
log=$n
finish "$gui_img"

has_line "$log" 'GUI open 1 4 /BIN/SHELL'
result "$edited" | jq -e '.lines[0] | test("not found") | not' >/dev/null ||
    fail "Backspace did not edit the command line: $(result "$edited" | jq -c .lines)"
has_line "$clicked" '/> ls /SYS'
result "$log" | jq -e '.lines | map(select(startswith("GUI focus"))) ==
    ["GUI focus 0", "GUI focus 1", "GUI focus 0", "GUI focus 2", "GUI focus 0", "GUI focus 3"]' \
    >/dev/null || fail "focus changes: $(result "$log" | jq -c .lines)"
result "$log" | jq -e '.lines | map(select(startswith("GUI frame"))) ==
    ["GUI frame MAIN", "GUI frame TOOLS", "GUI frame MAIN", "GUI frame X"]' >/dev/null ||
    fail "frame switches: $(result "$log" | jq -c .lines)"
# The mouse-documentation line (row 46) names what each button does over the item under the
# pointer, and the who line (row 47) the focused pane's task. split makes pane 1 (task 6: GUI 2,
# rescue SHELL 3, MAIN's SHELL 4, HOLD 5) with the divider at x = 512, a click gives pane 0 and
# task 4 the focus, and ls in a new pane shows - once it ends. Friendly's labels are upper.
# doc_at X Y: a pointer move to X, Y, a step, and a glyph_read of row 46, left in $n.
doc_at() {
    send 1 "$(motion "$1" "$2")"
    clocks "$STEP_CLOCKS"
    call glyph_read '{"x":0,"y":46,"w":128,"h":1}'
    n=$calls
}
# doc_is N TEXT: glyph_read call N's line is TEXT, padded with blanks.
doc_is() {
    result "$1" | jq -e --arg text "$2" '.lines[0] | rtrimstr(" ") == $text' >/dev/null ||
        fail "the mouse line should say '$2': $(result "$1" | jq -c .lines)"
}
start doc
cmdline split
call glyph_read '{"x":0,"y":47,"w":128,"h":1}'
who_split=$calls
doc_at 100 300
over_pane=$n
doc_at 512 300
over_divider=$n
doc_at 24 8
over_frame=$n
doc_at 40 728
over_cmdline=$n
doc_at 8 8
over_bar=$n
send 1 "$(motion 100 300)" "$LEFT_DOWN" "$LEFT_UP"
clocks "$STEP_CLOCKS"
call glyph_read '{"x":0,"y":47,"w":128,"h":1}'
who_clicked=$calls
cmdline "ls /SYS"
clocks 20000000
call glyph_read '{"x":0,"y":47,"w":128,"h":1}'
who_done=$calls
finish "$gui_img"

doc_is "$over_pane" " L: FOCUS  M: -  R: -"
doc_is "$over_divider" " L: DRAG TO RESIZE  M: -  R: -"
doc_is "$over_frame" " L: SHOW FRAME MAIN  M: -  R: -"
doc_is "$over_cmdline" " L: TYPE A COMMAND  M: -  R: -"
doc_is "$over_bar" " L: -  M: -  R: -"
result "$who_split" | jq -e '.lines[0] | test("  TASK 6  ")' >/dev/null ||
    fail "the who line should show task 6: $(result "$who_split" | jq -c .lines)"
result "$who_clicked" | jq -e '.lines[0] | test("  TASK 4  ")' >/dev/null ||
    fail "the who line should show task 4: $(result "$who_clicked" | jq -c .lines)"
result "$who_done" | jq -e '.lines[0] | test("  TASK -  ")' >/dev/null ||
    fail "the who line should show no task once LS has ended: $(result "$who_done" | jq -c .lines)"

echo "gui route: Backspace, a click in a pane, a frame-bar button, the command line, the mouse line and the who line passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
