#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: pixels.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# Pixel panes and scene panes (system/gui/pixel_pane.HC, scene_pane.HC, GUI plan G2 Task 5) on the
# real kernel through MCP, in the Friendly theme. Each new pane is the right half of MAIN's, at
# x 512, with its title strip on row 1, so its body starts at (512, 32):
# - pixels 128 64 /BIN/TST/PAINTER (tests/kernel/programs/painter.c) shows the painter's surface:
#   frame_read's raster indices at 4 points are the bytes PAINTER's pattern puts there, and the
#   composed colours are the palette entries 16 and above it set. A pointer motion over the pane
#   reaches PAINTER in pane-local pixels, which it marks with index 24; one over the text pane
#   reaches no program (ruling: only pixel panes get pointer events);
# - a program listed in /SYS/PIXELS.TXT gets a pixel pane of the listed size without pixels, and
#   the pane's body beyond the surface is the theme's body colour;
# - scene /BIN/TST/SCENEPANE pane leases the scene engine to the program, whose backdrop and sprite
#   show in the pane at 4 points; close ends it and gives the lease back, so a second scene pane
#   can lease it again.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-pixels-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

LOAD_CLOCKS=60000000 # loading a program linked with LIBGFX, and its first frames

# shellcheck source=tests/integration/gui/gui.sh
. "$(dirname "$0")/gui.sh"
# shellcheck source=tests/integration/gui/events.sh
. "$(dirname "$0")/events.sh"

# read_at X Y [LAYER]: queues a 1 x 1 frame_read at X, Y, composed or of LAYER, and leaves its call
# number in $n.
read_at() {
    if [ -n "${3:-}" ]; then
        call frame_read "{\"x\":$1,\"y\":$2,\"w\":1,\"h\":1,\"layer\":\"$3\"}"
    else
        call frame_read "{\"x\":$1,\"y\":$2,\"w\":1,\"h\":1}"
    fi
    n=$calls
}

# is N VALUE: frame_read call N's one pixel is VALUE.
is() {
    [ "$(result "$1" | jq -r '.rows[0]')" = "$2" ] || fail "frame_read $1 is $(result "$1" | jq -c .rows), not $2"
}

# isnt N VALUE: frame_read call N's one pixel is not VALUE.
isnt() {
    [ "$(result "$1" | jq -r '.rows[0]')" != "$2" ] || fail "frame_read $1 should not be $2"
}

# pixel_console N ID W H: console_list call N lists console ID as a pixel console of W x H.
pixel_console() {
    result "$1" | jq -e --argjson id "$2" --argjson w "$3" --argjson h "$4" '
        .consoles | map(select(.id == $id))[0] |
        .kind == "pixel" and .surface_w == $w and .surface_h == $h
    ' >/dev/null || fail "console $2 is not a $3 x $4 pixel console: $(result "$1" | jq -c .consoles)"
}

# A pixel pane: PAINTER's blocks at (5, 5), (123, 5), (5, 59) and (123, 59) are indices 16, 19, 20
# and 23, which it sets to 102030, a0b0c0, 112244 and 99bbdd. A motion to (552, 52) is (40, 20) in
# the pane, marked with index 24 at (552, 52); one to (100, 40), over pane 0, must not reach it, or
# (612, 72) would be marked.
start pixel
cmdline "pixels 128 64 /BIN/TST/PAINTER"
clocks "$LOAD_CLOCKS"
for at in "517 37" "635 37" "517 91" "635 91"; do
    # shellcheck disable=SC2086
    read_at $at raster
done
raw=$((n - 3))
for at in "517 37" "635 37" "517 91" "635 91"; do
    # shellcheck disable=SC2086
    read_at $at
done
rgb=$((n - 3))
send 1 "$(motion 100 40)" "$(motion 552 52)"
clocks "$STEP_CLOCKS"
read_at 552 52 raster
marked=$n
read_at 612 72 raster
unmarked=$n
call console_list
consoles=$calls
cells 1
log=$n
finish "$gui_img"

has_line "$log" 'GUI open 1 4 /BIN/TST/PAINTER'
pixel_console "$consoles" 4 128 64
is "$raw" 10
is $((raw + 1)) 13
is $((raw + 2)) 14
is $((raw + 3)) 17
is "$rgb" 102030
is $((rgb + 1)) a0b0c0
is $((rgb + 2)) 112244
is $((rgb + 3)) 99bbdd
is "$marked" 18
isnt "$unmarked" 18

# /SYS/PIXELS.TXT lists PAINTER at 64 x 32: its blocks at (5, 5) and (59, 27) are 16 and 17, and
# (612, 42), right of the surface, is the body colour, index 1.
gui_disk listed FRIENDLY
printf '# a test list\n\n/BIN/TST/PAINTER 64 32\n' >"$scratch/pixels.txt"
"$disk_tool" "$scratch/listed.img" write "$scratch/pixels.txt" /SYS/PIXELS.TXT >/dev/null ||
    fail "cannot write PIXELS.TXT"
start listed
cmdline "/BIN/TST/PAINTER"
clocks "$LOAD_CLOCKS"
read_at 517 37 raster
first=$n
read_at 571 59 raster
read_at 612 42 raster
call console_list
consoles=$calls
finish "$scratch/listed.img"

pixel_console "$consoles" 4 64 32
is "$first" 10
is $((first + 1)) 11
is $((first + 2)) 01

# A scene pane: SCENEPANE's scene is 320 x 240 of backdrop 00ff00 with a red ff0000 sprite of 8 x 8
# at (16, 16). Outside the scene, (912, 332) is not the scene. After close, task_list has no
# SCENEPANE, and a second scene pane leases the scene engine again. close, then Up Up recalling
# the scene command, in 11 events, which console_send delivers as one chunk of 16 and so the GUI
# takes in one event drain: the third scene pane is not refused (ruling R21).
start scene
cmdline "scene /BIN/TST/SCENEPANE pane"
clocks "$LOAD_CLOCKS"
for at in "612 132" "812 232" "531 51" "912 332"; do
    # shellcheck disable=SC2086
    read_at $at
done
scene=$((n - 3))
cmdline close
clocks "$STEP_CLOCKS"
read_at 612 132
closed=$n
call task_list
tasks=$calls
cmdline "scene /BIN/TST/SCENEPANE pane"
clocks "$LOAD_CLOCKS"
read_at 612 132
again=$n
up=$((0x01010052))
call console_send "{\"id\":1,\"events\":[$F10,$(chars close),117440522,$F10,$up,$up,117440522]}"
clocks "$LOAD_CLOCKS"
read_at 612 132
drained=$n
cells 1
log=$n
finish "$gui_img"

has_line "$log" 'GUI open 1 4 /BIN/TST/SCENEPANE'
is "$scene" 00ff00
is $((scene + 1)) 00ff00
is $((scene + 2)) ff0000
isnt $((scene + 3)) 00ff00
has_line "$log" 'GUI close 1'
isnt "$closed" 00ff00
result "$tasks" | jq -e '[.tasks[] | select(.name | test("SCENEPANE"))] == []' >/dev/null ||
    fail "SCENEPANE outlived close: $(result "$tasks" | jq -c .tasks)"
[ "$(result "$log" | jq '.lines | map(select(test("^GUI scene [0-9]+ [0-9]+$"))) | length')" -eq 3 ] ||
    fail "three scene panes should each lease the scene engine: $(result "$log" | jq -c .lines)"
is "$again" 00ff00
is "$drained" 00ff00

echo "gui pixels: a pixel pane, pointer events, /SYS/PIXELS.TXT and a scene pane passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
