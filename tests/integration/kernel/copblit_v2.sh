#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: copblit_v2.sh MCP KERNEL DISK-TOOL SYSTEM-IMG SYSTEM-V2-IMG COPBLIT1
# COPBLIT2, the copper-blitter demo on LIBG2 (system/graphics/v2, V2 library plan Task 16), on a
# V2 machine with the oracle sizes: 120 frames publish within 122 vertical blanks, and the last
# frame shows the recorded golden raster indices at fixed places (sky, spark, stage line, the
# shadow and the object box). The bench run prints g2_submit's edges for the frame list
# unchanged and rebuilt. COPBLIT1 (tests/integration/kernel/libg2/demo.c), the V1 demo's frame
# code, runs 120 frames on a V1 machine for comparison. The figures go to the perf log.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
system_v2_img=$5
copblit1=$6

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"copblit-v2-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

line_of() {
    jq -r -s --argjson id "$1" --arg prefix "$2" \
        'map(select(.id == $id))[0].result.structuredContent.lines[] | select(startswith($prefix))' "$out"
}

# The golden raster indices of the last frame (frame 120): sky 01 at (0, 0), a spark 03 at
# (23, 27), the stage line 02 at (0, 152), the shadow 04 at (320, 429), and the object box's
# cleared sky 01 at its top left corner (187, 175).
GRAPHICS_ARGS='--graphics v2 --tram-input-kib 512 --tram-map-kib 64'
start v2
keys 'run /DEMO/COPBLIT2 test 120\n'
clocks 150000000
screen
for at in "0 0" "23 27" "0 152" "320 429" "187 175"; do
    # shellcheck disable=SC2086
    set -- $at
    call frame_read "{\"x\":$1,\"y\":$2,\"w\":1,\"h\":1,\"layer\":\"raster\"}"
done
finish "$system_v2_img"
result=$(line_of 1001 'COPBLIT2 frames')
echo "copblit v2: $result $(line_of 1001 "COPBLIT2 submit")"
frames=$(echo "$result" | awk '{print $3}')
blanks=$(echo "$result" | awk '{print $5}')
[ "$frames" = 120 ] && [ "$blanks" -le 122 ] || fail "copblit_v2: not 120 frames in 122 blanks: $result"
golden=$(jq -r -s 'map(select(.id > 2000 and .id <= 2005)) | sort_by(.id) |
    map(.result.structuredContent.rows[0]) | join(" ")' "$out")
[ "$golden" = "01 03 02 04 01" ] || fail "copblit_v2: the last frame's indices: $golden"

start bench
cmd 'run /DEMO/COPBLIT2 bench' 100000000
finish "$system_v2_img"
echo "copblit v2: $(line_of 1001 'COPBLIT2 submit')"

unset GRAPHICS_ARGS
cp "$system_img" "$scratch/v1.img"
"$disk_tool" "$scratch/v1.img" put "$copblit1" /BIN/TST/COPBLIT1
start v1
cmd 'run /BIN/TST/COPBLIT1' 150000000
finish "$scratch/v1.img"
echo "copblit v1: $(line_of 1001 'COPBLIT1 frames')"
echo "copblit v2: 120 frames at 60 Hz and the golden indices passed"
