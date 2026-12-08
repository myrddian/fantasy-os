#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: fullscreen.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# Full-screen programs (system/gui/fullscreen.HC, GUI plan G2 Task 5, ADR 0028 Amendment 1) on the
# real kernel through MCP. /DEMO/GFXPANEL opens LIBGFX DEFAULT on a text console, which is
# buffered 1024 x 768, so run from the command line it borrows the GUI's screen:
# - the GUI logs GUI lent T and the screen shows GFXPANEL's panel;
# - Ctrl+Alt+F12 (input_push) holds it and brings the GUI back with an End/Keep prompt; k keeps
#   it, logging GUI held T, and held lists it; resume T gives it the screen again;
# - q ends GFXPANEL, which brings the GUI back with every pane redrawn;
# - e at the End/Keep prompt ends the held program instead;
# - Review Focus 5: a held GFXPANEL killed from the rescue SHELL on console 2 (ruling R1), reached
#   with Ctrl+Alt+F2, drops out of held, and resume then says not held: T. Ctrl+Alt+F12 comes back.
# - a held GFXPANEL killed before the End/Keep answer: the prompt gives way to ended: T and typing
#   reaches the panes again;
# - a divider drag whose release came while lent does not stick after the screen comes back.
# Task ids are handed out in turn: GUI 2, the rescue SHELL 3, MAIN's SHELL 4, HOLD 5, so GFXPANEL
# is 6, which GUI lent 6 confirms.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-fullscreen-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

LEND_CLOCKS=60000000   # loading GFXPANEL with LIBGFX, the borrow and its first present
HOLD_CLOCKS=30000000   # the hold's save of both pages, about 8.1 M edges, and the GUI's redraw
RESUME_CLOCKS=30000000 # the restore, about 8.1 M edges
END_CLOCKS=30000000    # GFXPANEL's end and the GUI's redraw
KEY_CLOCKS=5000000     # a console key and the switch it asks for
PANEL=3282b8           # GFXPANEL's panel colour at (330, 300)
LCTRL=224
LALT=226
F2=59
F12=69

# shellcheck source=tests/integration/gui/gui.sh
. "$(dirname "$0")/gui.sh"
# shellcheck source=tests/integration/gui/events.sh
. "$(dirname "$0")/events.sh"

# console_key SCANCODE: Ctrl+Alt+SCANCODE pressed and released as raw input, which the kernel
# takes before any console, then a few frames.
console_key() {
    for code in "$LCTRL" "$LALT" "$1"; do
        push $((0x01010000 | code))
    done
    for code in "$1" "$LALT" "$LCTRL"; do
        push $((0x01000000 | code))
    done
    clocks "$KEY_CLOCKS"
}

# panel: queues a frame_read of one pixel inside GFXPANEL's panel and leaves its call in $n.
panel() {
    call frame_read '{"x":330,"y":300,"w":1,"h":1}'
    n=$calls
}

# cmdline_row: queues a glyph_read of the command line and leaves its call in $n.
cmdline_row() {
    call glyph_read '{"x":0,"y":45,"w":128,"h":1}'
    n=$calls
}

# says N TEXT: glyph_read call N's line is TEXT.
says() {
    result "$1" | jq -e --arg text "$2" '.lines == [$text]' >/dev/null ||
        fail "the command line should say '$2': $(result "$1" | jq -c .lines)"
}

# Lend, hold, keep, resume and end.
start lend
cmdline gfxpanel
clocks "$LEND_CLOCKS"
panel
lent=$n
console_key "$F12"
clocks "$HOLD_CLOCKS"
panel
back=$n
cmdline_row
prompt=$n
send 1 "$(chars k)"
clocks "$STEP_CLOCKS"
cmdline held
cmdline_row
held=$n
call task_list
tasks=$calls
cmdline "resume 6"
clocks "$RESUME_CLOCKS"
panel
resumed=$n
call console_send '{"id":4,"text":"q"}'
clocks "$END_CLOCKS"
panel
ended=$n
call glyph_read '{"x":0,"y":1,"w":128,"h":1}'
titles=$calls
cells 1
log=$n
finish "$gui_img"

result "$log" | jq -e '.lines | map(select(test("^GUI (lent|held|resume|returned) "))) ==
    ["GUI lent 6", "GUI held 6", "GUI resume 6", "GUI lent 6", "GUI returned 6"]' >/dev/null ||
    fail "lend, hold, resume and end: $(result "$log" | jq -c .lines)"
is_panel() {
    [ "$(result "$1" | jq -r '.rows[0]')" = "$PANEL" ] || fail "$2: $(result "$1" | jq -c .rows)"
}
not_panel() {
    [ "$(result "$1" | jq -r '.rows[0]')" != "$PANEL" ] || fail "$2"
}
is_panel "$lent" "GFXPANEL's panel is not on the screen once lent"
not_panel "$back" "the hold key did not bring the GUI back"
says "$prompt" " held 6: e ends it, k keeps it"
says "$held" " held: 6 GFXPANEL"
result "$tasks" | jq -e '.tasks | map(select(.id == 6))[0].state == "held"' >/dev/null ||
    fail "GFXPANEL is not held: $(result "$tasks" | jq -c .tasks)"
is_panel "$resumed" "resume 6 did not give GFXPANEL the screen"
not_panel "$ended" "GFXPANEL's end did not bring the GUI back"
result "$titles" | jq -e '.lines[0] | test("^ /BIN/SHELL +/DEMO/GFXPANEL  DONE 0 *$")' >/dev/null ||
    fail "the panes were not redrawn: $(result "$titles" | jq -c .lines)"

# e ends the held GFXPANEL: its pane shows done, and it is never kept.
start end
cmdline gfxpanel
clocks "$LEND_CLOCKS"
console_key "$F12"
clocks "$HOLD_CLOCKS"
send 1 "$(chars e)"
clocks 20000000
call task_list
tasks=$calls
cmdline_row
ended=$n
call glyph_read '{"x":64,"y":1,"w":64,"h":1}'
title=$calls
cells 1
log=$n
finish "$gui_img"

result "$tasks" | jq -e '.tasks | map(select(.id == 6)) == []' >/dev/null ||
    fail "e did not end GFXPANEL: $(result "$tasks" | jq -c .tasks)"
says "$ended" " ended 6"
result "$title" | jq -e '.lines[0] | test("DONE")' >/dev/null ||
    fail "GFXPANEL's pane does not show it ended: $(result "$title" | jq -c .lines)"
lacks_line "$log" 'GUI held 6'

# Review Focus 5: keep GFXPANEL held, kill it from the rescue SHELL, then held and resume.
start rescue
cmdline gfxpanel
clocks "$LEND_CLOCKS"
console_key "$F12"
clocks "$HOLD_CLOCKS"
send 1 "$(chars k)"
clocks "$STEP_CLOCKS"
console_key "$F2"
keys 'kill 6\n'
clocks "$STEP_CLOCKS"
console_key "$F12"
clocks "$STEP_CLOCKS"
cells 2
rescue=$n
cmdline held
cmdline_row
held=$n
cmdline "resume 6"
cmdline_row
resume=$n
call task_list
tasks=$calls
cells 1
log=$n
finish "$gui_img"

has_line "$log" 'GUI held 6'
has_line "$rescue" '/> kill 6'
result "$tasks" | jq -e '.tasks | map(select(.id == 6)) == []' >/dev/null ||
    fail "the rescue SHELL did not end GFXPANEL: $(result "$tasks" | jq -c .tasks)"
says "$held" " held: none"
says "$resume" " not held: 6"
lacks_line "$log" 'GUI resume 6'

# Killed before the answer: hold GFXPANEL, kill it from the rescue SHELL without answering, and come
# back. Once a second the GUI drops the question, saying ended: 6, and F11 then typing into pane 0
# reaches its SHELL rather than the question.
start asked
cmdline gfxpanel
clocks "$LEND_CLOCKS"
console_key "$F12"
clocks "$HOLD_CLOCKS"
console_key "$F2"
keys 'kill 6\n'
clocks "$STEP_CLOCKS"
console_key "$F12"
clocks 20000000
cmdline_row
dropped=$n
send 1 "$F11"
type_gui "ls /SYS"
clocks "$STEP_CLOCKS"
cells 3
typed=$n
finish "$gui_img"

says "$dropped" " ended: 6"
has_line "$typed" '/> ls /SYS'

# A drag across a lend. split makes the divider at x = 512; a left press on it starts a drag, and
# Return then runs GFXPANEL from the command line. The release comes while lent and is dropped.
# After q ends GFXPANEL, a move to x = 300 must not resize pane 0's console (console 3).
start drag
cmdline split
call console_list
before=$calls
call console_send "{\"id\":1,\"events\":[$F10,$(chars gfxpanel),$(motion 512 300),$LEFT_DOWN,117440522]}"
clocks "$LEND_CLOCKS"
send 1 "$LEFT_UP"
call console_send '{"id":5,"text":"q"}'
clocks "$END_CLOCKS"
send 1 "$(motion 300 300)"
clocks "$STEP_CLOCKS"
call console_list
after=$calls
cells 1
log=$n
finish "$gui_img"

has_line "$log" 'GUI returned 7'
columns() {
    result "$1" | jq -c '.consoles | map(select(.id == 3))[0] | [.w, .h]'
}
[ "$(columns "$after")" = "$(columns "$before")" ] ||
    fail "a drag stuck across the lend resized pane 0: $(columns "$before") then $(columns "$after")"

echo "gui fullscreen: lending, the hold key, keep, held, resume, the end, End at the prompt, Review Focus 5, a kill before the answer and a drag across a lend passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
