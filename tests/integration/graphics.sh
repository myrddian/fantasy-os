#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

monitor=$1
fixture=$2
demo=$3
vblanks=$4
videobench=$5
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

hex_bytes() {
    od -An -tx1 -j "$2" -N "$3" "$1" | tr -d '[:space:]'
}

pixel() {
    hex_bytes "$1" "$(($2 + 3 * ($3 * $5 + $4)))" 3
}

"$monitor" --native "$fixture" --max-clocks 20000000 --frame "$scratch/fixture.ppm" > "$scratch/run"
grep -q '^Halted at ' "$scratch/run"
grep -q ' TOS=0000000F$' "$scratch/run"
test "$(wc -c < "$scratch/fixture.ppm" | tr -d '[:space:]')" = 921615
test "$(pixel "$scratch/fixture.ppm" 15 640 4 4)" = 24b600
test "$(pixel "$scratch/fixture.ppm" 15 640 9 9)" = 24b655
test "$(pixel "$scratch/fixture.ppm" 15 640 20 20)" = 000000

frame="$scratch/demo.ppm"
"$monitor" --native "$demo" --vblanks "$vblanks" --frame "$frame" > "$scratch/run"
test "$(wc -c < "$frame" | tr -d '[:space:]')" = 2359312
test "$(hex_bytes "$frame" 0 16)" = 50360a31303234203736380a3235350a
published=$(sed -n "s/^Video: frames=$vblanks published=\([0-9][0-9]*\) .* dropped=0$/\1/p" "$scratch/run")
test "$published" -ge 60

test "$(pixel "$frame" 16 1024 20 20)" = 484855
test "$(pixel "$frame" 16 1024 700 500)" = 9191aa
test "$(pixel "$frame" 16 1024 108 116)" = 3060c0
test "$(pixel "$frame" 16 1024 424 352)" = f0d040
test "$(pixel "$frame" 16 1024 100 100)" = 6d6d55

"$monitor" --native "$demo" --vblanks 60 --save "$scratch/mid.c32s" > "$scratch/run"
"$monitor" --restore "$scratch/mid.c32s" --vblanks "$((vblanks - 60))" \
    --frame "$scratch/replay.ppm" > "$scratch/run"
cmp "$frame" "$scratch/replay.ppm"
"$videobench" --iterations 1 > "$scratch/bench"
grep -q '^render_edges=175616 ' "$scratch/bench"
grep -q '^copper_render_edges=177663 blit_edges=1579040 ' "$scratch/bench"
cat "$scratch/bench"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
