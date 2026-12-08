#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx-prepared.sh MCP KERNEL DISK-TOOL SYSTEM-IMG LIBGFX EXAMPLE LEASE-TEST
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
library=$5
example=$6
lease_test=$7

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libgfx-prepared","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=20000000

. "$(dirname "$0")/session.sh"

"$disk_tool" "$system_img" get /SYS/LIB/LIBGFX.O "$scratch/installed.o"
cmp "$library" "$scratch/installed.o"
cp "$system_img" "$scratch/prepared.img"
"$disk_tool" "$scratch/prepared.img" put "$example" /BIN/TST/GFXPREP
"$disk_tool" "$scratch/prepared.img" put "$lease_test" /BIN/TST/PREPLSE

start gfx-prepared
call sequencer_state
cmd 'run /BIN/TST/GFXPREP'
call sequencer_state
cmd 'run /BIN/TST/PREPLSE' 90000000
finish "$scratch/prepared.img"
expect 1 '/> run /BIN/TST/GFXPREP' '
    (.[0] | test("^Tile upload overlapped room planning \\([1-9][0-9]* words\\)$")) and
    (.[1] | test("^Palette and scene position published on frame [0-9]+$")) and
    .[2:5] == ["Armed publication cancelled before its target", "exit 0", "/>"]
'
jq -e -s '
    map(select(.id == 2001 or .id == 2002) | .result.structuredContent) as $samples |
    ($samples[0].channels | map(.generation) | add) as $before |
    ($samples[1].channels | map(.generation) | add) as $after |
    ($samples | all(.available)) and $after - $before == 3 and
    all($samples[1].channels[]; (.state == 0 or .state == 9 or .state == 10) and
        (.owns_latch | not))
' "$out" >/dev/null || fail 'expected three hardware starts and terminal channels'
expect 2 '/> run /BIN/TST/PREPLSE' '
    .[0:5] == ["Prepared display lease handoff passed", "Prepared tile lease handoff passed",
              "Staged and raw jobs lease handoff passed", "exit 0", "/>"]
'
jq -rs 'map(select(.id == 1001))[0].result.structuredContent.lines[] |
    select(startswith("Tile upload overlapped") or startswith("Palette and scene position"))' "$out"
echo 'libgfx prepared: immutable inputs, overlap, chosen-blank publication, completion and cancellation passed'
echo 'libgfx prepared lease: active jobs block lease; staged, terminal and raw jobs permit it'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
