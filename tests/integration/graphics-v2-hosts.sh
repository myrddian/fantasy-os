#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Graphics V2 host tools (Stage 6): the monitor's selection options, the V2 video line, the
# headless export of a V2 frame and the snapshot round trip, driven by one bare-metal fixture.

set -eu

monitor=$1
fixture=$2
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

hex_bytes() {
    od -An -tx1 -j "$2" -N "$3" "$1" | tr -d '[:space:]'
}

# pixel FILE X Y: the RGB of a pixel of a 1024-wide PPM with a 16-byte header.
pixel() {
    hex_bytes "$1" "$((16 + 3 * ($3 * 1024 + $2)))" 3
}

expect_pixel() {
    test "$(pixel "$1" "$2" "$3")" = "$4"
}

# monitor_v2_export
"$monitor" --graphics v2 --native "$fixture" --vblanks 4 --frame "$scratch/f.ppm" > "$scratch/run"
test "$(wc -c < "$scratch/f.ppm" | tr -d '[:space:]')" = 2359312
for point in "4 5" "11 5" "4 8" "11 8"; do
    # shellcheck disable=SC2086
    expect_pixel "$scratch/f.ppm" $point 3282b8
done
for point in "3 5" "12 5" "4 4" "4 9"; do
    # shellcheck disable=SC2086
    expect_pixel "$scratch/f.ppm" $point 101820
done

# monitor_v2_video_line
line=$(sed -n 's/^Video: frames=4 started=1 published=1 frame_cost=\([0-9][0-9]*\) commit_refusals=0 upload_refusals=0$/\1/p' "$scratch/run")
test -n "$line"
test "$line" -gt 4161

# monitor_v1_refuses_fixture
if "$monitor" --native "$fixture" --vblanks 4 > "$scratch/v1" 2>&1; then
    exit 1
fi
grep -q '^Faulted at ' "$scratch/v1"
grep -q 'TOS=F005C304' "$scratch/v1"

# monitor_v2_snapshot
"$monitor" --graphics v2 --native "$fixture" --vblanks 4 --save "$scratch/s.c32s" > /dev/null
test "$(wc -c < "$scratch/s.c32s" | tr -d '[:space:]')" = 70051808
test "$(od -An -tu4 -j 12 -N 20 "$scratch/s.c32s" | tr -s '[:space:]' ' ' | sed 's/^ //; s/ $//')" = \
    "2 65536 16384 32768 16777216"
"$monitor" --restore "$scratch/s.c32s" --vblanks 1 --frame "$scratch/g.ppm" > /dev/null
cmp "$scratch/f.ppm" "$scratch/g.ppm"
if "$monitor" --graphics v1 --restore "$scratch/s.c32s" --vblanks 1 > /dev/null 2> "$scratch/err"; then
    exit 1
fi
grep -qi 'v1' "$scratch/err"
grep -qi 'v2' "$scratch/err"
if "$monitor" --graphics v2 --vram-mib 32 --restore "$scratch/s.c32s" --vblanks 1 > /dev/null \
    2> "$scratch/err"; then
    exit 1
fi
grep -qi 'vram' "$scratch/err"

# monitor_usage
for bad in "--graphics v3" "--vram-mib 16" "--graphics v1 --tram-map-kib 16" "--graphics v2 --vram-mib 17"; do
    status=0
    # shellcheck disable=SC2086
    "$monitor" $bad --native "$fixture" > /dev/null 2> "$scratch/err" || status=$?
    test "$status" = 2
    grep -q '^Usage: cons32-monitor' "$scratch/err"
done
