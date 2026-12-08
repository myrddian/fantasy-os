#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: cmdline.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# The command line (system/gui/cmdline.HC, complete.HC, commands.HC, history.HC and saved.HC, GUI
# plan G2 Task 4) on the real kernel through MCP, typed into console 1 as the keyboard would:
# - a program: grep opens a pane that shows its output, and its title shows done 0 once it ends;
# - save G keeps the last command in /HOME/USER/COMMANDS.TXT, and G runs it again;
# - an unknown name shows not found: NAME and opens no pane;
# - Up walks the history, which /HOME/USER/HISTORY.TXT keeps across a reboot of the kept disk;
# - Tab completes a program name and a directory;
# - a key's release goes where its press went, so Return's release never reaches the pane, and
#   F12 gives the typing back to the frame's pane;
# - a hand-edited COMMANDS.TXT loads its good lines and counts the bad ones (Review Focus 3), a
#   saved command wins over a program of its name, and forget removes one, keeping the other lines.
# /README.TXT has no KERNEL, so the plan's grep -n KERNEL would end with done 1: CONS-32 is used.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-cmdline-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

# shellcheck source=tests/integration/gui/gui.sh
. "$(dirname "$0")/gui.sh"
# shellcheck source=tests/integration/gui/events.sh
. "$(dirname "$0")/events.sh"

TAB=$((0x0101002B))
UP=$((0x01010052))
RETURN_DOWN=$((0x01010028))
RETURN_UP=$((0x01000028))
RETURN_CHAR=117440522
BACKSPACE_CHAR=117440520
GREP='grep -n CONS-32 /README.TXT'
# A pane's program has ended once PaneCheck, once a second, has seen it.
DONE_CLOCKS=40000000

# row45: queues a glyph_read of the command line and leaves its call number in $n.
row45() {
    call glyph_read '{"x":0,"y":45,"w":128,"h":1}'
    n=$calls
}

# line_is N TEXT: glyph_read call N's only line is TEXT.
line_is() {
    result "$1" | jq -e --arg line "$2" '.lines == [$line]' >/dev/null ||
        fail "row 45 should be '$2': $(result "$1" | jq -c .lines)"
}

# opens N: console_cells call N's GUI open lines, as a JSON array.
opens() {
    result "$1" | jq -c '.lines | map(select(startswith("GUI open")))'
}

# A program, save, a saved command, an unknown name and the history, keeping the disk.
start run
cmdline "$GREP"
clocks "$DONE_CLOCKS"
cells 4
ran=$n
call glyph_read '{"x":64,"y":1,"w":64,"h":1}'
title=$calls
cmdline "save G"
cmdline G
clocks "$DONE_CLOCKS"
cells 5
again=$n
cmdline nosuch
row45
missing=$n
send 1 "$F10" "$UP"
clocks "$STEP_CLOCKS"
row45
up=$n
cells 1
log=$n
finish "$gui_img" "$scratch/run-out.img"

has_line "$ran" '1:CONS-32 system disk'
result "$title" | jq -e '.lines[0] | test("^ /BIN/GREP  done 0$"; "i")' >/dev/null ||
    fail "grep's title does not show done 0: $(result "$title" | jq -c .lines)"
has_line "$again" '1:CONS-32 system disk'
[ "$(opens "$log")" = '["GUI open 0 3 /BIN/SHELL","GUI open 1 4 /BIN/GREP","GUI open 2 5 /BIN/GREP"]' ] ||
    fail "panes opened: $(opens "$log")"
line_is "$missing" ' not found: nosuch'
line_is "$up" ' > nosuch'
"$disk_tool" "$scratch/run-out.img" get /HOME/USER/COMMANDS.TXT "$scratch/commands.txt" >/dev/null ||
    fail "save G wrote no /HOME/USER/COMMANDS.TXT"
[ "$(cat "$scratch/commands.txt")" = "G=$GREP" ] ||
    fail "COMMANDS.TXT: $(cat "$scratch/commands.txt")"
"$disk_tool" "$scratch/run-out.img" get /HOME/USER/HISTORY.TXT "$scratch/history.txt" >/dev/null ||
    fail "no /HOME/USER/HISTORY.TXT"
[ "$(cat "$scratch/history.txt")" = "$(printf '%s\nsave G\nG\nnosuch' "$GREP")" ] ||
    fail "HISTORY.TXT: $(cat "$scratch/history.txt")"

# After a reboot of the kept disk, Up recalls the history from HISTORY.TXT.
start reboot
send 1 "$F10" "$UP"
clocks "$STEP_CLOCKS"
row45
first=$n
send 1 "$UP" "$UP"
clocks "$STEP_CLOCKS"
row45
third=$n
finish "$scratch/run-out.img"

line_is "$first" ' > nosuch'
line_is "$third" ' > save G'

# Completion. /DEMO holds ROBOLISP and ROBOMAZE, so rob completes to their common robo, and robol
# to robolisp and a space (the x typed after it shows the space). /SYS/TH completes to /SYS/THEMES/.
start complete
send 1 "$F10" "$(chars rob)" "$TAB"
clocks "$STEP_CLOCKS"
row45
rob=$n
send 1 "$(chars l)" "$TAB" "$(chars x)"
clocks "$STEP_CLOCKS"
row45
robol=$n
erase=$(i=0; while [ $i -lt 12 ]; do printf '%s,' "$BACKSPACE_CHAR"; i=$((i + 1)); done)
send 1 "${erase%,}" "$(chars /SYS/TH)" "$TAB"
clocks "$STEP_CLOCKS"
row45
themes=$n
finish "$gui_img"

line_is "$rob" ' > robo'
line_is "$robol" ' > robolisp x'
line_is "$themes" ' > /SYS/THEMES/'

# Keys: EVENTS in the MAIN pane reads two events and a character. An empty command line run with
# Return's press, character and release must leave it a, b and c only. Then F10 and F12 back to
# MAIN give the typing to MAIN's pane, not the command line.
start keys
call console_send '{"id":3,"text":"/BIN/TST/EVENTS\n"}'
clocks "$STEP_CLOCKS"
send 1 "$F10" "$RETURN_DOWN" "$RETURN_CHAR" "$RETURN_UP" "$(chars abc)"
clocks "$STEP_CLOCKS"
cells 3
events=$n
cmdline "frame TOOLS"
send 1 "$F10" "$F12"
type_gui "ls /SYS"
clocks "$STEP_CLOCKS"
cells 3
main=$n
cells 1
log=$n
finish "$gui_img"

has_line "$events" 'EVENTS 07000061 07000062 00000063'
has_line "$main" '/> ls /SYS'
[ "$(opens "$log")" = '["GUI open 0 3 /BIN/SHELL","GUI open 1 4 /BIN/SHELL"]' ] ||
    fail "panes opened: $(opens "$log")"

# Review Focus 3: a hand-edited COMMANDS.TXT with a blank line, a line without = and a name of 41
# characters loads its good lines and logs the 2 bad ones; the blank line is no command. LS, a
# saved command, wins over /BIN/LS. forget L removes L and keeps every other line as written.
gui_disk saved FRIENDLY
long=AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA
printf 'L=ls /SYS\n\nNOEQUALS\n%s=ls /BIN\nLS=%s\n' "$long" "$GREP" >"$scratch/fixture.txt"
"$disk_tool" "$scratch/saved.img" mkdir /HOME/USER >/dev/null || fail "cannot make /HOME/USER"
"$disk_tool" "$scratch/saved.img" write "$scratch/fixture.txt" /HOME/USER/COMMANDS.TXT >/dev/null ||
    fail "cannot write the fixture COMMANDS.TXT"
start saved
cmdline L
clocks "$STEP_CLOCKS"
cells 4
listed=$n
cmdline ls
clocks "$STEP_CLOCKS"
cells 5
grepped=$n
cmdline "forget L"
cmdline L
row45
forgotten=$n
cells 1
log=$n
finish "$scratch/saved.img" "$scratch/saved-out.img"

has_line "$log" 'GUI commands skipped 2'
result "$listed" | jq -e '.lines | any(test("THEMES/"))' >/dev/null ||
    fail "L did not run ls /SYS: $(result "$listed" | jq -c .lines)"
has_line "$grepped" '1:CONS-32 system disk'
[ "$(opens "$log")" = '["GUI open 0 3 /BIN/SHELL","GUI open 1 4 /BIN/LS","GUI open 2 5 /BIN/GREP"]' ] ||
    fail "panes opened: $(opens "$log")"
line_is "$forgotten" ' not found: L'
"$disk_tool" "$scratch/saved-out.img" get /HOME/USER/COMMANDS.TXT "$scratch/forgot.txt" >/dev/null ||
    fail "forget L left no COMMANDS.TXT"
[ "$(cat "$scratch/forgot.txt")" = "$(printf '\nNOEQUALS\n%s=ls /BIN\nLS=%s' "$long" "$GREP")" ] ||
    fail "COMMANDS.TXT after forget L: $(cat "$scratch/forgot.txt")"

echo "gui cmdline: a program and done 0, save and a saved command, not found, history across a reboot, completion, key releases and F12, and a hand-edited COMMANDS.TXT passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
