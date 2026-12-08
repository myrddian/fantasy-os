#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx_glyphs.sh MCP KERNEL DISK-TOOL SYSTEM-IMG PROGRAM
# The LIBGFX glyph plane calls, banded blits, BlitWait and the Blitter v2 calls on the guest
# kernel, read back through MCP glyph_read while the plane is shown and after the kernel's
# task-end restore. Map row 10 holds samples of the pixels a vertical-blank queue drew.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
program=$5

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"glyphs-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

cp "$system_img" "$scratch/glyphs.img"
"$disk_tool" "$scratch/glyphs.img" put "$program" /BIN/TST/GLYPHS

start glyphs
keys 'run /BIN/TST/GLYPHS\n'
clocks 50000000
clocks 50000000
clocks 50000000
screen
call glyph_read '{"x":2,"y":3,"w":5,"h":1}'
call glyph_read '{"x":0,"y":2,"w":8,"h":2}'
call glyph_read '{"x":0,"y":10,"w":6,"h":1}'
keys '\n'
clocks 20000000
screen
call glyph_read '{"x":2,"y":3,"w":5,"h":1}'
finish "$scratch/glyphs.img"

expect 1 '/> run /BIN/TST/GLYPHS' '.[0] == "GLYPHS checks passed"'
expect 2 '/> run /BIN/TST/GLYPHS' '.[0] == "GLYPHS checks passed" and index("exit 0") != null'

# HELLO in colours 15 on 1: glyph | 15 << 12 | 1 << 20.
jq -e -s '
    (map({key: (.id | tostring), value: .result.structuredContent}) | from_entries) as $r |
    [1110088, 1110085, 1110092, 1110092, 1110095] as $hello |
    ($r["2001"] | .lines == ["HELLO"] and .cells == [$hello] and
        .control == 1 and .font == 0 and .origin == 0 and .display.control == 1) and
    ($r["2002"] | .lines == ["", "  HELLO"] and .cells == [[0,0,0,0,0,0,0,0], [0,0] + $hello + [0]]) and
    ($r["2003"] | (.cells[0] | map(. % 4096)) == [100, 130, 200, 219, 207, 0]) and
    ($r["2004"] | .lines == ["HELLO"] and .cells == [$hello] and .control == 0 and .display.control == 0)
' "$out" >/dev/null ||
    fail "glyph_read: $(jq -s -c 'map(select(.id > 2000) | .result.structuredContent)' "$out")"
echo "libgfx glyphs: glyph plane calls, banded blits, BlitWait, Blitter v2 queue and glyph_read passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
