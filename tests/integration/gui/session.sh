#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: session.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# The GUI session program, its themes and chrome (system/gui, GUI plan G2 Task 1) on the real
# kernel through MCP. gui.img boots /BIN/GUI with THEME=FRIENDLY: console 1 logs the theme, the
# frame bar's raster is the theme's bar index, the who line names the user, the theme and the
# free disk, /HOME/USER/BIN exists, listed by the rescue SHELL on console 2, and the desktop's
# raster, under the MAIN pane, is the desktop index. With THEME=WORK
# every chrome pixel is black or white. A FRIENDLY.THM with a bad palette line falls back to the
# built-in Workstation colours and logs its line (Review Focus 4).
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-session-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

# shellcheck source=tests/integration/gui/gui.sh
. "$(dirname "$0")/gui.sh"

# Friendly at boot: bar is index 8, ff004d.
start friendly
call console_cells '{"id":1}'
call frame_read '{"x":0,"y":0,"w":1,"h":1,"layer":"raster"}'
call frame_read '{"x":0,"y":0,"w":1,"h":1}'
call glyph_read '{"x":0,"y":47,"w":128,"h":1}'
call console_send '{"id":2,"text":"ls -1 /HOME/USER\n"}'
clocks "$STEP_CLOCKS"
call console_cells '{"id":2}'
call glyph_read '{"x":0,"y":0,"w":128,"h":1}'
call frame_read '{"x":480,"y":360,"w":2,"h":2,"layer":"raster"}'
finish "$gui_img" "$scratch/friendly-out.img"

has_line 1 'GUI theme FRIENDLY'
result 2 | jq -e '.rows == ["08"]' >/dev/null || fail "frame bar raster at (0, 0): $(result 2)"
result 3 | jq -e '.rows == ["ff004d"]' >/dev/null || fail "frame bar colour at (0, 0): $(result 3)"
free=$(free_kib "$scratch/friendly-out.img")
result 4 | jq -e --arg free "${free}K" '
    .lines[0] as $who | ($who | test("\\bUSER\\b")) and ($who | test("\\bFRIENDLY\\b")) and
    ($who | test("\\b" + $free + "\\b"))
' >/dev/null || fail "who line without USER, FRIENDLY and ${free}K: $(result 4 | jq -c .lines)"
result 6 | jq -e '.lines | index("BIN/") != null' >/dev/null ||
    fail "the rescue SHELL lists no /HOME/USER/BIN: $(result 6 | jq -c .lines)"
# Friendly's frame bar is in 16 x 16 cells (Task 6): a margin, MAIN's icon cell and a blank.
result 7 | jq -e '.lines == ["   MAIN"]' >/dev/null || fail "frame bar: $(result 7 | jq -c .lines)"
# The full-area MAIN pane (ruling R6) covers the desktop, so its raster index, 5, is read instead.
result 8 | jq -e '.rows == ["0505", "0505"]' >/dev/null || fail "desktop raster: $(result 8)"

# Workstation: black 000000 and white ffffff, palette entries 0 and 15, only.
gui_disk work WORK
start work
call console_cells '{"id":1}'
chrome_reads
finish "$scratch/work.img"

has_line 1 'GUI theme WORK'
only 2 2 00 0f
only 3 6 000000 ffffff
shows 3 6 000000 ffffff
only 4 2 00 0f
only 5 6 000000 ffffff
shows 5 6 000000 ffffff
only 6 2 00 0f

# A broken FRIENDLY.THM: a palette word that is not hex. Workstation colours, and the line logged.
gui_disk broken FRIENDLY
sed 's/^palette=000000 1d2b53/palette=000000 zzzzzz/' "$(dirname "$0")/../../../system/themes/FRIENDLY.THM" \
    >"$scratch/FRIENDLY.THM"
line=$(grep -n '^palette=' "$scratch/FRIENDLY.THM" | cut -d: -f1)
"$disk_tool" "$scratch/broken.img" write "$scratch/FRIENDLY.THM" /SYS/THEMES/FRIENDLY.THM >/dev/null ||
    fail "cannot write the broken FRIENDLY.THM"
start broken
call console_cells '{"id":1}'
chrome_reads
finish "$scratch/broken.img"

has_line 1 "GUI theme error FRIENDLY.THM:$line"
has_line 1 'GUI theme WORK'
only 2 2 00 0f
only 3 6 000000 ffffff
only 4 2 00 0f
only 5 6 000000 ffffff
only 6 2 00 0f
echo "gui session: Friendly at boot, the home directory, Workstation and a broken theme passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
