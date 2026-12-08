#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: themes.sh MCP KERNEL.c32n DISK-TOOL GUI-IMG
# Switching themes, Friendly's icons and pane borders (system/gui/look.HC, icons.HC, border.HC,
# GUI plan G2 Task 6) on the real kernel through MCP:
# - theme WORK then theme FRIENDLY, given live: palette entries 0 to 15 equal each file's palette
#   (PAINTER S paints them as 16 stripes in a 64 x 16 pixel pane, the right half of MAIN, whose
#   body starts at (512, 32)), each switch logs GUI theme NAME, the who line names the theme, the
#   frame bar's first icon at (16, 0) is icon.shell at 2x, the shown frame's icon_back on icon,
#   and pane 0's border is the theme's: a light grey line with rounded corners in Friendly, a
#   black line with square ones in Workstation;
# - a live switch keeps the panes' console cells, recolours their glyph cells by the textmap and
#   turns the large-font frame bar band off in Workstation and on again in Friendly;
# - a scene pane keeps showing its scene after theme WORK, as its key follows the body colour;
# - theme NOSUCH given live keeps the current theme and reports it (Review Focus 4, ruling R5);
# - a missing theme file at boot (THEME=NOSUCH) falls back to the Workstation colours and logs the
#   problem (Review Focus 4, ruling R5);
# - labels: Friendly shows a pane title in upper case, Workstation as written;
# - nothing else changes: the same keys, commands and history give the same console cells in both.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
gui_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gui-themes-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'

LOAD_CLOCKS=60000000 # loading a program linked with LIBGFX, and its first frames
DONE_CLOCKS=20000000 # a pane's program ending and PaneCheck, once a second, seeing it
UP=$((0x01010052))
THEMES=$(dirname "$0")/../../../system/themes

# shellcheck source=tests/integration/gui/gui.sh
. "$(dirname "$0")/gui.sh"
# shellcheck source=tests/integration/gui/events.sh
. "$(dirname "$0")/events.sh"

# palette_of NAME: /SYS/THEMES/NAME.THM's palette words, one a line, in lower case.
palette_of() {
    sed -n 's/^palette=//p' "$THEMES/$1.THM" | tr ' ' '\n' | tr 'A-F' 'a-f' | grep .
}

# swatch: queues a frame_read of the PAINTER S stripes and leaves its call in $n.
swatch() {
    call frame_read '{"x":512,"y":40,"w":64,"h":1}'
    n=$calls
}

# palette_is N NAME: frame_read call N, a swatch, shows NAME.THM's palette entries 0 to 15.
palette_is() {
    pixels "$1" 6 | awk 'NR % 4 == 1' >"$scratch/swatch.txt"
    palette_of "$2" | cmp -s - "$scratch/swatch.txt" ||
        fail "palette entries 0 to 15 are not $2's: $(tr '\n' ' ' <"$scratch/swatch.txt")"
}

# icon_rows NAME FG BG: icon.NAME of FRIENDLY.THM at 2x, 16 rows of 16 pixels, FG on BG.
icon_rows() {
    sed -n "s/^icon\\.$1=//p" "$THEMES/FRIENDLY.THM" | tr ' ' '\n' | awk -v fg="$2" -v bg="$3" '
        NF {
            row = ""
            for (i = 1; i <= 8; i++) {
                p = substr($0, i, 1) == "#" ? fg : bg
                row = row p p
            }
            print row
            print row
        }'
}

# at X Y: queues a composed 1 x 1 frame_read and leaves its call in $n.
at() {
    call frame_read "{\"x\":$1,\"y\":$2,\"w\":1,\"h\":1}"
    n=$calls
}

# is N VALUE: frame_read call N's one pixel is VALUE.
is() {
    [ "$(result "$1" | jq -r '.rows[0]')" = "$2" ] || fail "frame_read $1 is $(result "$1" | jq -c .rows), not $2"
}

# borders: queues reads of pane 0's border, the left half of the pane area: its right edge at
# (511, 100), the bottom edge at (100, 719), and its bottom left corner (0, 719) and (1, 718).
# Leaves the first call in $n.
borders() {
    at 511 100
    at 100 719
    at 0 719
    at 1 718
    n=$((n - 3))
}

# Live switching, from Friendly at boot.
start switch
cmdline "pixels 64 16 /BIN/TST/PAINTER S"
clocks "$LOAD_CLOCKS"
swatch
friendly_boot=$n
cmdline "theme WORK"
swatch
work=$n
call glyph_read '{"x":0,"y":47,"w":128,"h":1}'
work_who=$calls
borders
work_borders=$n
cmdline "theme FRIENDLY"
swatch
friendly=$n
call frame_read '{"x":16,"y":0,"w":16,"h":16}'
icon=$calls
call glyph_read '{"x":0,"y":47,"w":128,"h":1}'
friendly_who=$calls
borders
friendly_borders=$n
cmdline "theme NOSUCH"
swatch
kept=$n
call frame_read '{"x":16,"y":0,"w":16,"h":16}'
kept_icon=$calls
call glyph_read '{"x":0,"y":45,"w":128,"h":1}'
message=$calls
cells 1
log=$n
finish "$gui_img"

palette_is "$friendly_boot" FRIENDLY
palette_is "$work" WORK
palette_is "$friendly" FRIENDLY
palette_is "$kept" FRIENDLY
result "$log" | jq -e '.lines | map(select(startswith("GUI theme"))) ==
    ["GUI theme FRIENDLY", "GUI theme WORK", "GUI theme FRIENDLY", "GUI theme error NOSUCH.THM:0"]' \
    >/dev/null || fail "theme switches: $(result "$log" | jq -c .lines)"
result "$work_who" | jq -e '.lines[0] | test("\\bWORK\\b")' >/dev/null ||
    fail "the who line does not name WORK: $(result "$work_who" | jq -c .lines)"
result "$friendly_who" | jq -e '.lines[0] | test("\\bFRIENDLY\\b")' >/dev/null ||
    fail "the who line does not name FRIENDLY: $(result "$friendly_who" | jq -c .lines)"
# MAIN is the shown frame, so its icon is inverted: icon_back (2, 7e2553) on icon (7, fff1e8).
icon_rows shell 7e2553 fff1e8 >"$scratch/icon.txt"
[ "$(wc -l <"$scratch/icon.txt")" -eq 16 ] || fail "FRIENDLY.THM has no 8-row icon.shell"
result "$icon" | jq -r '.rows[]' | cmp -s - "$scratch/icon.txt" ||
    fail "the frame bar's first icon is not icon.shell at 2x: $(result "$icon" | jq -c .rows)"
result "$kept_icon" | jq -r '.rows[]' | cmp -s - "$scratch/icon.txt" ||
    fail "theme NOSUCH changed the frame bar's icon: $(result "$kept_icon" | jq -c .rows)"
result "$message" | jq -e '.lines == [" cannot load theme: NOSUCH"]' >/dev/null ||
    fail "theme NOSUCH is not reported: $(result "$message" | jq -c .lines)"
# Workstation: black 1-pixel rules, square corners. Friendly: the title colour, c2c3c7, rounded,
# so the corner pixel is the desktop, 5f574f, and the one inside it the border.
is "$work_borders" 000000
is $((work_borders + 1)) 000000
is $((work_borders + 2)) 000000
is $((friendly_borders)) c2c3c7
is $((friendly_borders + 1)) c2c3c7
is $((friendly_borders + 2)) 5f574f
is $((friendly_borders + 3)) c2c3c7

# A live switch with pane content on screen. LS's listing in pane 0 (console 3) stays as it was
# through theme WORK and theme FRIENDLY, while its glyph cells take each theme's textmap colours
# for attribute 07 (Friendly 6 on 1, Workstation 0 on 15) and the frame bar goes from the
# large-font band (display Copper on, 16 x 16 cells) to 8 x 16 text (Copper off) and back.
# live_reads: queues console_cells 3, a glyph_read of the pane's first console row, one of the
# frame bar and video_inspect, and leaves the first call in $n.
live_reads() {
    call console_cells '{"id":3}'
    call glyph_read '{"x":0,"y":2,"w":16,"h":1}'
    call glyph_read '{"x":0,"y":0,"w":128,"h":1}'
    call video_inspect
    n=$((calls - 3))
}

# live_is N FG BG BAR COPPER: live_reads from call N show cell 1 of the pane's first row in FG on
# BG, the frame bar as BAR and the display Copper enabled as COPPER.
live_is() {
    result $(($1 + 1)) | jq -e --argjson fg "$2" --argjson bg "$3" '
        .cells[0][1] | ((. / 4096 | floor) % 256) == $fg and ((. / 1048576 | floor) % 256) == $bg
    ' >/dev/null || fail "pane cells are not $2 on $3: $(result $(($1 + 1)) | jq -c .cells)"
    result $(($1 + 2)) | jq -e --arg bar "$4" '.lines == [$bar]' >/dev/null ||
        fail "frame bar is not '$4': $(result $(($1 + 2)) | jq -c .lines)"
    result $(($1 + 3)) | jq -e --argjson on "$5" '.display_copper.effective.enabled == $on' >/dev/null ||
        fail "display Copper is not enabled=$5: $(result $(($1 + 3)) | jq -c .display_copper)"
}

start live
type_gui "ls /SYS"
clocks "$STEP_CLOCKS"
live_reads
before=$n
cmdline "theme WORK"
live_reads
as_work=$n
cmdline "theme FRIENDLY"
live_reads
back=$n
finish "$gui_img"

result "$before" | jq -e '.lines | index("/> ls /SYS") != null' >/dev/null ||
    fail "pane 0 shows no listing: $(result "$before" | jq -c .lines)"
for n in "$as_work" "$back"; do
    [ "$(result "$n" | jq -c .lines)" = "$(result "$before" | jq -c .lines)" ] ||
        fail "the switch changed console 3: $(result "$n" | jq -c .lines)"
done
live_is "$before" 6 1 "   MAIN" true
live_is "$as_work" 0 15 "  MAIN" false
live_is "$back" 6 1 "   MAIN" true

# A scene pane through a switch: its composition key follows the body colour, so SCENEPANE's
# backdrop, 00ff00, still shows in the pane body at (612, 132) after theme WORK.
start scene
cmdline "scene /BIN/TST/SCENEPANE pane"
clocks "$LOAD_CLOCKS"
at 612 132
scene_friendly=$n
cmdline "theme WORK"
at 612 132
scene_work=$n
finish "$gui_img"

is "$scene_friendly" 00ff00
is "$scene_work" 00ff00

# A missing theme file at boot: Workstation colours, and the problem logged.
gui_disk nosuch NOSUCH
start nosuch
cells 1
chrome_reads
finish "$scratch/nosuch.img"

has_line 1 'GUI theme error NOSUCH.THM:0'
has_line 1 'GUI theme WORK'
only 2 2 00 0f
only 3 6 000000 ffffff
only 4 2 00 0f
only 5 6 000000 ffffff
only 6 2 00 0f

# same_script NAME DISK: keys typed into pane 0, a command typed as written in lower case, which
# opens pane 1 (console 4), and history's Up running it again in pane 2 (console 5). Leaves the
# console_cells calls for consoles 3, 4 and 5 in $first and the title strip of pane 1 in $title.
same_script() {
    start "$1"
    type_gui "ls /SYS"
    clocks "$STEP_CLOCKS"
    cmdline "/bin/ls /SYS"
    call console_send "{\"id\":1,\"events\":[$F10,$UP,117440522]}"
    clocks "$DONE_CLOCKS"
    cells 3
    first=$n
    cells 4
    cells 5
    call glyph_read '{"x":64,"y":1,"w":64,"h":1}'
    title=$calls
    finish "$2"
}

same_script labels_friendly "$gui_img"
for i in 0 1 2; do
    result $((first + i)) | jq -c .lines >"$scratch/friendly-$i.json"
done
result "$title" | jq -e '.lines[0] | test("^ /BIN/LS  DONE 0 *$")' >/dev/null ||
    fail "Friendly's pane title is not in upper case: $(result "$title" | jq -c .lines)"

gui_disk labels_work WORK
same_script labels_work "$scratch/labels_work.img"
result "$title" | jq -e '.lines[0] | test("^ /bin/ls  done 0 *$")' >/dev/null ||
    fail "Workstation's pane title is not as written: $(result "$title" | jq -c .lines)"
for i in 0 1 2; do
    result $((first + i)) | jq -c .lines | cmp -s - "$scratch/friendly-$i.json" ||
        fail "console $((3 + i)) differs between the themes: $(result $((first + i)) | jq -c .lines)"
done
grep -q 'THEMES' "$scratch/friendly-2.json" || fail "pane 2 shows no listing: $(cat "$scratch/friendly-2.json")"
echo "gui themes: switching live, icons, borders, a switch over pane content, a scene pane, a missing theme, labels and the same cells passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
