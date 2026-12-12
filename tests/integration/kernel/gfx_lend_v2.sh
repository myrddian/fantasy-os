#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: gfx_lend_v2.sh MCP KERNEL.c32n SYSTEM-IMG
# A LIBGFX lender on a Graphics V2 machine (spec/abi/kernel-v9.md#the-callers, owner decision Q2
# (a)). /BIN/TST/GFXLEND (tests/kernel/programs/gfxlend.c) draws in 640 x 480, lends its screen
# to a thread that borrows and exits, and draws again once the returned event comes. The kernel
# hands the screen back with its bind frame and the working set zero, so the V2 driver must
# rebind itself: the second fill and present return 0 and the screen shows the second colour.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"gfx-lend-v2-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000
RUN_CLOCKS=150000000 # the open, the borrow, the return's bind frame and a present
GRAPHICS_ARGS='--graphics v2'
ROW='{"x":0,"y":0,"w":16,"h":1,"layer":"raster"}'
LAST_ROW='{"x":624,"y":479,"w":16,"h":1,"layer":"raster"}'

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

start lend
keys 'run /BIN/TST/GFXLEND\n'
clocks "$RUN_CLOCKS"
screen
call frame_read "$ROW"
call frame_read "$LAST_ROW"
finish
jq -e -s 'map(select(.id == 1001))[0].result.structuredContent.lines |
    any(. == "GFXLEND lent 1 returned 3 ended 5 fill 0 present 0")' "$out" >/dev/null ||
    fail "the lender's lines: $(jq -s -c 'map(select(.id == 1001))[0].result.structuredContent.lines' "$out")"
for call in 2001 2002; do
    rows=$(jq -r -s --argjson id "$call" \
        'map(select(.id == $id))[0].result.structuredContent.rows | join(" ")' "$out")
    [ "$rows" = "2a2a2a2a2a2a2a2a2a2a2a2a2a2a2a2a" ] ||
        fail "the lender's picture after the return, frame_read $call: $rows"
done
echo "gfx lend v2: a LIBGFX lender draws again after its borrower returns"
