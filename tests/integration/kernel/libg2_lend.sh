#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libg2_lend.sh MCP KERNEL DISK-TOOL SYSTEM-V2-IMG EPOCH [all]
# LIBG2 on kernel ABI v9 (spec/abi/libg2-v1.md#holds-and-the-epoch): EPOCH, the probe
# tests/integration/kernel/libg2/epoch.c, lends its screen to a copy of itself whose g2_open
# borrows and publishes, sees CONFLICT while lent and LOST after, and restores. Then
# handover_race hands the screen over before chosen guarded spans of the lender's work (with
# "all", before every span: make test-slow), and lost_after_hold holds a drawing borrower with
# the hold key and compares its eight rectangles after the resume with a run without the hold.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
epoch=$5
sweep=${6:-}
RACE_CLOCKS=2000000000
CHUNK_CLOCKS=20000000000 # 400 clock requests a session, below the screen's request ids
CHUNK_SPANS=66

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libg2-lend-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000
GRAPHICS_ARGS='--graphics v2 --tram-input-kib 512 --tram-map-kib 64'

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

cp "$system_img" "$scratch/v2.img"
"$disk_tool" "$scratch/v2.img" put "$epoch" /BIN/TST/G2EPOCH
start lend
cmd 'run /BIN/TST/G2EPOCH' 400000000
finish "$scratch/v2.img"
expect_lines 1 '/> run /BIN/TST/G2EPOCH' '/>' 'LIBG2 epoch checks passed' 'exit 0'
echo "libg2 lend: the borrow's g2_open, CONFLICT, LOST, g2_restore, timeouts and raw_lost passed"

# handover_race: each handover's racer exits 0 only when the lender wrote nothing after it.
# race_session ARGS CLOCKS: one session of the race with ARGS; prints the summary line.
race_session() {
    start race
    keys 'run /BIN/TST/G2EPOCH ' # the input FIFO takes 32 characters at a time
    clocks 1000000
    cmd "race$1" "$2"
    finish "$scratch/v2.img"
    jq -e -s 'map(select(.id == 1001))[0].result.structuredContent.lines as $l |
        ($l | any(test("^LIBG2 epoch race [0-9]+ spans of [0-9]+, pending span [0-9]+$"))) and
        ($l | any(. == "LIBG2 epoch checks passed"))' "$out" >/dev/null ||
        fail "handover_race$1: $(jq -s -c 'map(select(.id == 1001))[0].result.structuredContent.lines' "$out")"
    jq -r -s 'map(select(.id == 1001))[0].result.structuredContent.lines[] |
        select(test("^LIBG2 epoch race"))' "$out"
}
summary=$(race_session "" "$RACE_CLOCKS")
echo "$summary"
if [ "$sweep" = all ]; then
    spans=$(echo "$summary" | sed 's/.* spans of \([0-9]*\),.*/\1/')
    first=1
    while [ "$first" -le "$spans" ]; do
        race_session " $first $((first + CHUNK_SPANS - 1))" "$CHUNK_CLOCKS"
        first=$((first + CHUNK_SPANS))
    done
fi

# lost_after_hold: eight rectangles of the drawer, after a hold and resume and without one.
KEY_PRESS=16842752
KEY_RELEASE=16777216
rects() {
    for r in 0 1 2 3 4 5 6 7; do
        x=$((48 + 70 * r))
        y=$((38 + 50 * (r % 4)))
        call frame_read "{\"x\":$x,\"y\":$y,\"w\":4,\"h\":1,\"layer\":\"raster\"}"
    done
}
samples() {
    jq -r -s 'map(select(.id > 2000 and .id < 2009)) | sort_by(.id) |
        map(.result.structuredContent.rows | join("")) | join(" ")' "$out"
}
start hold
keys 'run /BIN/TST/G2EPOCH hold\n'
clocks 150000000
for code in 224 226 69; do
    push $((KEY_PRESS + code))
done
for code in 69 226 224; do
    push $((KEY_RELEASE + code))
done
clocks 250000000
rects
screen
finish "$scratch/v2.img"
held=$(samples)
jq -e -s 'map(select(.id == 1001))[0].result.structuredContent.lines |
    any(. == "LIBG2 lender resumes 0") and any(test("^LIBG2 drawer lost, restore 0$"))' \
    "$out" >/dev/null ||
    fail "lost_after_hold: $(jq -s -c 'map(select(.id == 1001))[0].result.structuredContent.lines' "$out")"
start nohold
keys 'run /BIN/TST/G2EPOCH nohold\n'
clocks 400000000
rects
finish "$scratch/v2.img"
plain=$(samples)
[ "$held" = "$plain" ] || fail "lost_after_hold: after the hold $held, without it $plain"
case $plain in
    "21212121 22222222 23232323 24242424 25252525 26262626 27272727 28282828") ;;
    *) fail "lost_after_hold: the rectangles are not drawn: $plain" ;;
esac
echo "libg2 lend: handover_race and lost_after_hold passed"
