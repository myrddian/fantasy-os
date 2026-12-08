#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx.sh MCP KERNEL DISK-TOOL SYSTEM-IMG LIBGFX PROBE
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
library=$5
probe=$6

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libgfx-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

"$disk_tool" "$system_img" get /SYS/LIB/LIBGFX.O "$scratch/installed.o"
cmp "$library" "$scratch/installed.o"
cp "$system_img" "$scratch/gfx.img"
"$disk_tool" "$scratch/gfx.img" put "$probe" /BIN/TST/GFXPROBE

start gfx
keys 'run /BIN/TST/GFXPROBE\n'
clocks 50000000
clocks 50000000
clocks 50000000
screen
finish "$scratch/gfx.img"
expect 1 '/> run /BIN/TST/GFXPROBE' '
    (.[0] | test("^LIBGFX raster copy edges ([0-9]+ ){4}[0-9]+$")) and
    (.[1] | test("^LIBGFX batch edges ([0-9]+ ){4}[0-9]+$")) and
    .[2:5] == ["LIBGFX core checks passed", "exit 0", "/>"]
'
jq -rs 'map(select(.id == 1001))[0].result.structuredContent.lines[] |
    select(startswith("LIBGFX batch edges ") or startswith("LIBGFX raster copy edges "))' "$out"
echo "libgfx: packaged library, clipped drawing, progress, overlap, atlas and both raster pages passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
