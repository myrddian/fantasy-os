#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: consoles_mcp.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG GLYPHS-PROGRAM
# The console record's MCP tools (spec/abi/kernel-v6.md#the-console-record, ADR 0028 §5) on the
# real kernel. From SHELL, `VCON mcp` (tests/kernel/programs/vcon.c) makes console A with an LS
# listing and console B with a MORE that waits: console_list lists them, console_cells reads A's
# listing while console_read still shows SHELL, and console_send ends the MORE with a q. Sends to
# a console with no foreground and to a free id end without hanging, and a send that runs out of
# clocks leaves its request pending until the kernel's ticks finish it. frame_read reads the
# composed RGB and the raster indices of /DEMO/GFXPANEL's panel, and the composed glyph over
# the glyph plane that GLYPHS (tests/integration/graphics/glyphs.c) leaves shown.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
glyphs=$5
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"consoles-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=60000000 # boot, the mount, the session and loading /BIN/SHELL
STEP_CLOCKS=5000000  # one command
VCON_CLOCKS=30000000 # VCON up to the MORE on B, which waits for the test's q
PANEL_CLOCKS=40000000  # loading LIBGFX with the panel and its first present
GLYPHS_CLOCKS=50000000 # three of these: the glyph checks up to their wait for Enter

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# run_session ERROR-IDS: finish's run, where the tool calls 2000 + n for each n in ERROR-IDS, a
# JSON array, must be tool errors and every other request must succeed.
run_session() {
    "$mcp" "$kernel" --disk "$disk" <"$requests" >"$out" || fail "cons32-mcp failed"
    jq -e -s --argjson errors "$1" '
        ($errors | map(. + 2000)) as $want |
        all(.[]; .error == null and ((.result.isError // false) == (.id as $id | $want | index($id) != null)))
    ' "$out" >/dev/null || fail "unexpected results: $(jq -s -c 'map(select(.id != null) | {id, result})' "$out")"
}

# result N: tool call 2000 + N's structured content.
result() {
    jq -c -s "map(select(.id == 2000 + $1))[0].result.structuredContent" "$out"
}

# message N: tool call 2000 + N's text, which for a tool error says why.
message() {
    jq -r -s "map(select(.id == 2000 + $1))[0].result.content[0].text" "$out"
}

# Three hundred character events, as one JSON array.
many=$(jq -c -n '[range(300) | 117440512 + 97]')

disk=$system_img
start consoles
cmd 'run /BIN/TST/VCON mcp' "$VCON_CLOCKS"
call console_list
call console_cells '{"id":2}'
call console_send "{\"id\":2,\"events\":$many}"
call console_send '{"id":10,"text":"q"}'
call console_send '{"id":3,"text":"q"}'
call console_cells '{"id":10}'
clocks "$STEP_CLOCKS"
screen
call console_send '{"id":1,"text":"aaaaa","clocks":1}'
call console_send '{"id":1,"text":"a"}'
clocks "$STEP_CLOCKS"
call console_send '{"id":1,"text":"a"}'
run_session '[4, 6, 7, 8]'

expect 1 '/> run /BIN/TST/VCON mcp' 'all(.[]; . != "SHELL")'
result 1 | jq -e '
    (.consoles | map(.id)) == [1, 2, 3] and
    (.consoles[0] | .kind == "text" and .shown and .w == 80 and .h == 30 and .owner == -1) and
    (.consoles[1] | .kind == "text" and (.shown | not) and .w == 80 and .h == 30 and .owner > 1 and
        .cursor_y > 0 and .changes > 1) and
    (.consoles[2] | .w == 40 and .h == 10 and .owner == $owner)
' --argjson owner "$(result 1 | jq '.consoles[1].owner')" >/dev/null || fail "console_list: $(result 1)"
result 2 | jq -e '.w == 80 and .h == 30 and (.lines | length) == 30 and (.lines | index("SHELL") != null)' \
    >/dev/null || fail "console_cells: $(result 2)"
result 3 | jq -e '.pushed == 0' >/dev/null || fail "console_send to a console without a reader: $(result 3)"
result 5 | jq -e '.pushed == 1' >/dev/null || fail "console_send q: $(result 5)"
expect 2 'VCON A 2 size 4800 listing 1 changed 1' '.[0] == "VCON B 3 push 0 more 0"'
# One clock is not a tick, so the 5-event request stays pending and the next send is refused.
# Once clocks have run, the kernel has finished it and the slot takes a request again.
message 7 | grep -q 'did not finish the request within 1 clocks' || fail "console_send out of clocks: $(message 7)"
message 8 | grep -q 'earlier request still waits' || fail "console_send on a pending request: $(message 8)"
result 9 | jq -e '.pushed == 1' >/dev/null || fail "console_send after the pending request: $(result 9)"

# The panel: (320, 300) to (383, 363) lies inside its fill of colour 1, 3282b8.
start panel
cmd 'run /DEMO/GFXPANEL' "$PANEL_CLOCKS"
call frame_read '{"x":320,"y":300,"w":4,"h":4}'
call frame_read '{"x":320,"y":300,"w":4,"h":4,"layer":"raster"}'
call frame_read '{"x":1022,"y":0,"w":4,"h":1}'
call frame_read '{"x":0,"y":0,"w":65,"h":1}'
call frame_read '{"x":320,"y":300,"w":64,"h":64}'
run_session '[3, 4]'
result 1 | jq -e '.w == 4 and .h == 4 and .layer == "composed" and .rows == [range(4) | "3282b8" * 4]' \
    >/dev/null || fail "frame_read RGB: $(result 1)"
result 2 | jq -e '.layer == "raster" and .rows == [range(4) | "01010101"]' >/dev/null ||
    fail "frame_read raster: $(result 2)"
result 5 | jq -e '.w == 64 and .h == 64 and .rows == [range(64) | "3282b8" * 64]' >/dev/null ||
    fail "frame_read of 64 x 64: $(result 5 | cut -c1-300)"

# GLYPHS leaves HELLO at map cell (2, 3) in colours 15 on 1, ffffff on 0000aa. Font 0's cells are
# 8 x 16, so the H covers the pixels from (16, 48), and its bar is row 7.
cp "$system_img" "$scratch/glyphs.img"
"$disk_tool" "$scratch/glyphs.img" put "$glyphs" /BIN/TST/GLYPHS
disk=$scratch/glyphs.img
start glyphs
keys 'run /BIN/TST/GLYPHS\n'
clocks "$GLYPHS_CLOCKS"
clocks "$GLYPHS_CLOCKS"
clocks "$GLYPHS_CLOCKS"
call glyph_read '{"x":2,"y":3,"w":1,"h":1}'
call frame_read '{"x":16,"y":48,"w":8,"h":16}'
call frame_read '{"x":16,"y":48,"w":8,"h":16,"layer":"raster"}'
run_session '[]'
result 1 | jq -e '.lines == ["H"]' >/dev/null || fail "glyph_read: $(result 1)"
result 2 | jq -e '
    ([.rows[] | range(0; 48; 6) as $i | .[$i:$i + 6]] | unique) == ["0000aa", "ffffff"] and
    .rows[7] == "0000aa" + "ffffff" * 6 + "0000aa"
' >/dev/null ||
    fail "frame_read over the glyph plane shows no glyph: $(result 2)"
result 3 | jq -e '.layer == "raster" and (.rows | length) == 16 and all(.rows[]; length == 16)' >/dev/null ||
    fail "frame_read raster over the glyph plane: $(result 3)"
echo "consoles mcp: console_list, console_cells, console_send and frame_read passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
