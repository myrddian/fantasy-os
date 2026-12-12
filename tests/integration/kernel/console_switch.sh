#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: console_switch.sh MCP KERNEL.c32n SYSTEM-IMG [GRAPHICS]
# Text consoles and the graphics console (spec/abi/kernel-v6.md#console-switching, ADR 0028
# Amendment 1 A1) on the real kernel through MCP. /BIN/TST/GFXCON (tests/kernel/programs/gfxcon.c),
# run from SHELL in the background, takes raster 1 from a thread on a console of its own. The keys
# go in as raw events with input_push. Ctrl+Alt+F1 shows SHELL in raster 0 text mode, where ps
# lists the thread. Ctrl+Alt+F2 shows the thread's console, on which it says that it saw text
# mode while it ran. Ctrl+Alt+F12 gives it its display back, which it checks, and shows its
# console. Back on console 1, kill ends it and the console's display comes back. Last, a line of
# 32 characters, Enter included, fills the input FIFO at once: the kernel drains it 4 events at a
# time (ruling G1-R28), and SHELL gets every character in order. GRAPHICS, v1 or v2 (default
# v1), selects the machine's graphics device: GFXCON writes only display registers, which both
# keep, so the same steps hold on a Graphics V2 machine (spec/abi/kernel-v9.md#console-switching).
set -eu

mcp=$1
kernel=$2
system_img=$3
if [ "${4:-v1}" = v2 ]; then
    GRAPHICS_ARGS='--graphics v2'
fi
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"console-switch-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000  # one command
START_CLOCKS=20000000 # loading GFXCON and its thread's first frames
KEY_CLOCKS=3000000   # a key, the repaint it asks for and a few of the thread's frames

F1=58
F2=59
F12=69
LCTRL=224
LALT=226

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# console_key SCANCODE: Ctrl+Alt+SCANCODE, pressed and released, then a few frames.
console_key() {
    for code in "$LCTRL" "$LALT" "$1"; do
        push $((0x01010000 | code))
    done
    for code in "$1" "$LALT" "$LCTRL"; do
        push $((0x01000000 | code))
    done
    clocks "$KEY_CLOCKS"
}

# width CALL: the raster width of video_inspect call CALL, 640 in raster 0 and 1024 in raster 1.
width() {
    jq -r -s "map(select(.id == 2000 + $1))[0].result.structuredContent.width" "$out"
}

start switch
cmd 'run /BIN/TST/GFXCON &' "$START_CLOCKS"
call video_inspect
console_key "$F1"
screen
call video_inspect
cmd 'ps'
console_key "$F2"
screen
console_key "$F12"
screen
call video_inspect
console_key "$F1"
cmd 'kill 4'
call video_inspect
cmd 'abcdefghijklmnopqrstuvwxyz01234'
finish

expect 1 '/> run /BIN/TST/GFXCON &' 'any(.[]; endswith("GFXCON console 2 task 4"))'
[ "$(width 1)" = 1024 ] || fail "GFXCON did not take raster 1: width $(width 1)"
expect 2 '/> run /BIN/TST/GFXCON &' '.[0] == "task 3 started" and any(.[]; startswith("/>"))'
[ "$(width 2)" = 640 ] || fail "Ctrl+Alt+F1 did not set raster 0: width $(width 2)"
expect 3 '/> ps' 'any(.[]; test("gfxcon"))'
expect 4 'GFXCON drawing' '.[0] == "GFXCON text shown"'
expect 5 'GFXCON text shown' '.[0] == "GFXCON back, display 1 ran 1"'
[ "$(width 3)" = 1024 ] || fail "Ctrl+Alt+F12 did not give raster 1 back: width $(width 3)"
expect 6 '/> kill 4' '.[0] == "killed task 4" and any(.[]; endswith("GFXCON ended"))'
[ "$(width 4)" = 640 ] || fail "the console's display did not come back: width $(width 4)"
expect 7 '/> abcdefghijklmnopqrstuvwxyz01234' 'any(.[]; startswith("/>"))'
echo "console switch: text consoles and the graphics console passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
