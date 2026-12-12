#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: graphics-v2-system.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-V2-IMG EPOCH
# The system on a Graphics V2 machine with the oracle sizes (V2 library plan Task 15, the owner's
# scope cut of 2026-12-12: the GUI stays on LIBGFX and runs through the Stage 7 compatibility
# layer). SYSTEM-V2-IMG boots /BIN/GUI with THEME=FRIENDLY. consoles_v2: console 1 logs the
# theme and the rescue SHELL on console 2 lists /HOME/USER. gui_v2: the GUI's frame bar is
# drawn, MAIN's text pane runs /BIN/SHELL and shows a command's output, and the presents publish
# (FRAME_PUBLISHED advances). hold_resume_v2: EPOCH (tests/integration/kernel/libg2/epoch.c),
# run from MAIN's shell as the drawer that Task 16's demo will replace, borrows the GUI's screen;
# the hold key holds it, the GUI redraws, and the drawer's rectangles come back after LOST and
# g2_restore once the GUI's lender resumes it.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
epoch=$5
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"graphics-v2-system-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
GRAPHICS_ARGS='--graphics v2 --tram-input-kib 512 --tram-map-kib 64'
PANE=3 # MAIN's text pane, the GUI's console after the rescue SHELL's console 2

gui_tests=$(dirname "$0")/gui
# shellcheck source=tests/integration/gui/gui.sh
. "$gui_tests/gui.sh"
# shellcheck source=tests/integration/gui/events.sh
. "$gui_tests/events.sh"

gui_img=$scratch/base.img
cp "$system_img" "$gui_img"
"$disk_tool" "$gui_img" put "$epoch" /BIN/TST/G2EPOCH
gui_disk friendly FRIENDLY
gui_disk scene FRIENDLY
gui_disk hold FRIENDLY

published() {
    result "$1" | jq -r '.v2.frame_published'
}

start system
call console_cells '{"id":1}'
call console_send '{"id":2,"text":"ls -1 /HOME/USER\n"}'
clocks "$STEP_CLOCKS"
call console_cells '{"id":2}'
call video_inspect
call frame_read '{"x":0,"y":0,"w":1,"h":1,"layer":"raster"}'
call console_send '{"id":3,"text":"ls -1 /SYS\n"}'
clocks $((STEP_CLOCKS * 5))
call console_cells '{"id":3}'
call video_inspect
finish "$scratch/friendly.img"

has_line 1 'GUI theme FRIENDLY'
result 3 | jq -e '.lines | index("BIN/") != null' >/dev/null ||
    fail "consoles_v2: the rescue SHELL lists no /HOME/USER/BIN: $(result 3 | jq -c .lines)"
echo "graphics v2 system: consoles_v2 passed"
result 4 | jq -e '.device == 2' >/dev/null || fail "gui_v2: not a V2 machine: $(result 4)"
result 5 | jq -e '.rows == ["08"]' >/dev/null || fail "gui_v2: frame bar raster: $(result 5)"
result 7 | jq -e '.lines | index("THEMES/") != null' >/dev/null ||
    fail "gui_v2: MAIN's shell shows no ls output: $(result 7 | jq -c .lines)"
[ "$(published 4)" -ge 1 ] && [ "$(published 8)" -ge "$(published 4)" ] ||
    fail "gui_v2: no present published: $(published 4) then $(published 8)"
echo "graphics v2 system: gui_v2 passed"

# A scene pane, as tests/integration/gui/pixels.sh opens one, is not available on V2: the GUI
# opens no pane and leases nothing, so SceneLessee stays 0.
start scene
cmdline "scene /BIN/TST/SCENEPANE pane"
clocks 60000000
call console_cells '{"id":1}'
scene_log=$calls
call task_list
scene_tasks=$calls
finish "$scratch/scene.img"
has_line "$scene_log" 'GUI scene not available'
result "$scene_log" | jq -e '.lines | map(select(test("^GUI (scene [0-9]|open 1 )"))) == []' >/dev/null ||
    fail "gui_v2: a scene pane opened or leased: $(result "$scene_log" | jq -c .lines)"
result "$scene_tasks" | jq -e '[.tasks[] | select(.name | test("SCENEPANE"))] == []' >/dev/null ||
    fail "gui_v2: SCENEPANE runs: $(result "$scene_tasks" | jq -c .tasks)"
echo "graphics v2 system: the scene pane is not available, and nothing is leased"

# hold_resume_v2: the drawer borrows the GUI's screen (task 6: GUI 2, rescue SHELL 3, MAIN's SHELL
# 4, HOLD 5), the hold key brings the GUI back, k keeps it, resume 6 gives it the screen, and its
# rectangles are drawn again after LOST and g2_restore.
rects() {
    first_rect=$((calls + 1))
    for r in 0 1 2 3 4 5 6 7; do
        x=$((48 + 70 * r))
        y=$((38 + 50 * (r % 4)))
        call frame_read "{\"x\":$x,\"y\":$y,\"w\":4,\"h\":1,\"layer\":\"raster\"}"
    done
}
console_key() {
    for code in 224 226 "$1"; do
        push $((0x01010000 | code))
    done
    for code in "$1" 226 224; do
        push $((0x01000000 | code))
    done
    clocks 5000000
}
samples() {
    jq -r -s --argjson from "$1" 'map(select(.id >= 2000 + $from and .id < 2008 + $from)) |
        sort_by(.id) | map(.result.structuredContent.rows | join("")) | join(" ")' "$out"
}
RECTS="21212121 22222222 23232323 24242424 25252525 26262626 27272727 28282828"
start hold
cmdline "/BIN/TST/G2EPOCH drawer"
clocks 60000000
rects
lent=$first_rect
console_key 69
clocks 60000000
rects
back=$first_rect
send 1 "$(chars k)"
clocks "$STEP_CLOCKS"
cmdline "resume 6"
clocks 60000000
rects
resumed=$first_rect
call console_cells '{"id":1}'
log=$calls
call console_cells '{"id":4}'
pane=$calls
finish "$scratch/hold.img"
has_line "$pane" 'LIBG2 drawer lost, restore 0'
[ "$(samples "$lent")" = "$RECTS" ] ||
    fail "hold_resume_v2: the drawer's rectangles when lent: $(samples "$lent")"
[ "$(samples "$back")" != "$RECTS" ] || fail "hold_resume_v2: the hold key did not bring the GUI back"
[ "$(samples "$resumed")" = "$RECTS" ] ||
    fail "hold_resume_v2: after resume 6: $(samples "$resumed")"
result "$log" | jq -e '.lines | map(select(test("^GUI (lent|held|resume) "))) ==
    ["GUI lent 6", "GUI held 6", "GUI resume 6", "GUI lent 6"]' >/dev/null ||
    fail "hold_resume_v2: the GUI's log: $(result "$log" | jq -c .lines)"
echo "graphics v2 system: hold_resume_v2 passed"
