#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: scene_lease.sh MCP KERNEL.c32n SYSTEM-IMG
# The scene lease (spec/abi/kernel-v6.md#the-scene-lease, ADR 0028 Amendment 1 A4) on the real
# kernel through MCP: a game in a pane. /BIN/TST/SCENEPANE (tests/kernel/programs/scenepane.c),
# run from SHELL, owns raster 1 and leases the scene engine to a second SCENEPANE, which draws a
# backdrop and a sprite in a scene twice the pane's size, finds the Blitter and the composition
# refused, a SUBMIT while the Blitter runs refused as busy with no fence, and MOVER into tile RAM
# working, selects a scene Copper list that the owner's close and reopen of its own session must
# leave selected, and traps (Review Focus 7). The lease comes back and a
# third SCENEPANE leases it again, returns it and finds its session's scene calls refused. While
# the owner waits for a key, frame_read shows the game's scene inside the pane only: the key
# colour is painted past the pane, so only the clip stops it.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"scene-lease-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000    # one command
SCENE_CLOCKS=150000000 # three loads of SCENEPANE with LIBGFX, the scene and the trap

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

result() {
    jq -c -s "map(select(.id == 2000 + $1))[0].result.structuredContent.rows" "$out"
}

start scene
cmd 'run /BIN/TST/SCENEPANE' "$SCENE_CLOCKS"
call frame_read '{"x":196,"y":116,"w":32,"h":1}'
call frame_read '{"x":340,"y":100,"w":40,"h":1}'
call frame_read '{"x":200,"y":218,"w":2,"h":4}'
keys 'x'
clocks "$STEP_CLOCKS"
screen
finish

# Raster pixels 196 to 199 lie left of the pane; the scene's backdrop starts at 200, and the
# sprite at scene (16, 16) covers raster x 216 to 223 on row 116.
result 1 | jq -e '. == ["102030" * 4 + "00ff00" * 16 + "ff0000" * 8 + "00ff00" * 4]' >/dev/null ||
    fail "frame_read across the pane's left edge and the sprite: $(result 1)"
# The scene and the key both go on past x 360 and y 220, where the clip ends the pane.
result 2 | jq -e '. == ["00ff00" * 20 + "405060" * 20]' >/dev/null ||
    fail "frame_read across the pane's right edge: $(result 2)"
# The game's scene Copper makes the backdrop blue from scene line 100, raster row 200: it stays
# selected across the owner's close and reopen, whose GRAPHICS_RELEASE clears the selects.
result 3 | jq -e '. == ["0000ff" * 2, "0000ff" * 2, "405060" * 2, "405060" * 2]' >/dev/null ||
    fail "frame_read across the pane's bottom edge: $(result 3)"
expect 1 '/> run /BIN/TST/SCENEPANE' '
    index("SCENEPANE owner 1") != null and
    index("SCENEPANE game lease -1 open 0 blit 1 compose 1 mover 1 scene 1 copper 1") != null and
    index("SCENEPANE game busy blitter 1") != null and
    index("SCENEPANE trapped -1 lease 0 refused 1 lessee 0") != null and
    index("SCENEPANE again open 0 return 0 lessee 0 lost 1") != null and
    index("SCENEPANE again 0 lease 0") != null and
    index("SCENEPANE scene back 1") != null and index("SCENEPANE waiting") != null'
expect 2 'SCENEPANE waiting' '.[0:2] == ["exit 0", "/>"]'
echo "scene lease: a game in a pane, its trap and a second lease passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
