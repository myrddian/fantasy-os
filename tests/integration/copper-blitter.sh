#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

monitor=$1
demo=$2
disk=$3
desktop=${4:-}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

hex_bytes() {
    od -An -tx1 -j "$2" -N "$3" "$1" | tr -d '[:space:]'
}

pixel() {
    hex_bytes "$1" "$((15 + 3 * (640 * $3 + $2)))" 3
}

scanline() {
    dd if="$1" bs=1 skip="$((15 + 1920 * $2))" count=1920 2>/dev/null
}

check_showcase() {
    test "$(wc -c < "$1" | tr -d '[:space:]')" = 921615
    test "$(hex_bytes "$1" 0 15)" = 50360a363430203438300a3235350a
    test "$(cksum <"$1")" = "3748439292 921615"
    # Sky gradient, a star, and the split between the sky and stage.
    test "$(pixel "$1" 0 0)" = 16102e
    test "$(pixel "$1" 23 27)" = bbaddd
    test "$(pixel "$1" 0 149)" = f5c180
    test "$(pixel "$1" 0 152)" = fdc799
    # Logo bevel and the display Copper recolouring its scene colour below the split row.
    test "$(pixel "$1" 80 62)" = ffe7a3
    test "$(pixel "$1" 150 80)" = 93f3f5
    test "$(pixel "$1" 150 83)" = 55b5de
    # Filled vector face and its Blitter-drawn shadow.
    test "$(pixel "$1" 320 305)" = f7c475
    test "$(pixel "$1" 320 429)" = 100d22
}

# Boot timing is measured, not validated (ADR 0029 section 4): the demo is checked when it has
# published scene three, at whatever blank that is, and again at scene thirteen. The search keys
# off the published count alone, so a faster or slower build needs no retuning: it runs STRIDE
# blanks at a time from a snapshot while fewer scenes are out, then one blank at a time from the
# last snapshot before the target, so it costs about one boot. A frame's content depends only on
# how many scenes have been published, not on the blank.
STRIDE=8
SEARCH_LIMIT=600

# step_blanks STATE OUT BLANKS FRAME [OPTION...]: runs BLANKS from STATE into OUT, keeping the
# frame, and sets found_blank and published.
step_blanks() {
    from=$1
    to=$2
    blanks=$3
    image=$4
    shift 4
    "$monitor" "$@" --restore "$from" --vblanks "$blanks" --save "$to" --frame "$image" > "$scratch/run"
    found_blank=$(sed -n 's/^Video: frames=\([0-9][0-9]*\) .*/\1/p' "$scratch/run")
    published=$(sed -n 's/^Video: .* published=\([0-9][0-9]*\) .*/\1/p' "$scratch/run")
    grep -Eq "^Video: .* render_edges=(0|2753) .* dropped=0$" "$scratch/run"
}

# wait_published SCENES SNAPSHOT FRAME [OPTION...]: boots, or resumes from SNAPSHOT when it exists,
# and steps until the demo has published SCENES scenes, at most SEARCH_LIMIT blanks. Leaves that
# blank's frame in FRAME and its state in SNAPSHOT, and sets found_blank.
wait_published() {
    scenes=$1
    state=$2
    image=$3
    shift 3
    if [ ! -f "$state" ]; then
        "$monitor" --native "$demo" --disk "$disk" --vblanks 1 --save "$state" "$@" > "$scratch/run"
    fi
    while :; do
        step_blanks "$state" "$state.next" "$STRIDE" "$image" "$@"
        if [ "$published" -ge "$scenes" ]; then
            break
        fi
        mv "$state.next" "$state"
        if [ "$found_blank" -ge "$SEARCH_LIMIT" ]; then
            echo "Copper and Blitter showcase published $published of $scenes scenes" >&2
            exit 1
        fi
    done
    while :; do
        step_blanks "$state" "$state.next" 1 "$image" "$@"
        mv "$state.next" "$state"
        if [ "$published" -ge "$scenes" ]; then
            test "$published" -eq "$scenes"
            return 0
        fi
    done
}

first="$scratch/first.ppm"
snapshot="$scratch/showcase.snap"
wait_published 3 "$snapshot" "$first"
showcase_blank=$found_blank
check_showcase "$first"
if [ -n "$desktop" ]; then
    showcase_clock=$(((showcase_blank * 16000000 + 59) / 60))
    SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$desktop" --once --disk "$disk" \
        --vblanks "$showcase_blank" --frame "$scratch/desktop.ppm" "$demo" > "$scratch/desktop-run"
    grep -q "^Presented 640 x 480 framebuffer at clock $showcase_clock$" "$scratch/desktop-run"
    cmp "$first" "$scratch/desktop.ppm"
    echo "Copper and Blitter showcase monitor and SDL frames match at vblank $showcase_blank"
    exit 0
fi

later="$scratch/later.ppm"
cp "$snapshot" "$scratch/later.snap"
wait_published 13 "$scratch/later.snap" "$later"
later_blank=$found_blank
replay_blanks=$((later_blank - showcase_blank))
test "$(cksum <"$later")" = "4026297840 921615"
"$monitor" --restore "$snapshot" --vblanks "$replay_blanks" --frame "$scratch/restored.ppm" > "$scratch/restored-run"
grep -Eq "^Video: frames=$later_blank published=13 .* dropped=0$" "$scratch/restored-run"
cmp "$later" "$scratch/restored.ppm"

# Graphics memory is in the F01xxxxx window, so 32 MiB of RAM, with the kernel at its top, presents
# the same frames, and a 32 MiB snapshot replays them. The scenes' blanks are measured at 32 MiB
# too rather than assumed equal to 16 MiB's: the kernel and its page pool lie elsewhere, so a
# scene's edges differ a little, and ten scenes of about two blanks each can straddle one more
# blank boundary (with ADR 0034, scene 13 came one blank later at 32 MiB). Equal content per scene
# is what the window promises; the blank is timing, measured, not validated.
wait_published 3 "$scratch/large.snap" "$scratch/large.ppm" --ram-mib 32
large_showcase=$found_blank
cmp "$first" "$scratch/large.ppm"
cp "$scratch/large.snap" "$scratch/large-later.snap"
wait_published 13 "$scratch/large-later.snap" "$scratch/large-later.ppm" --ram-mib 32
large_later=$found_blank
cmp "$later" "$scratch/large-later.ppm"
"$monitor" --ram-mib 32 --restore "$scratch/large.snap" --vblanks "$((large_later - large_showcase))" \
    --frame "$scratch/large-restored.ppm" > "$scratch/large-run"
grep -Eq "^Video: frames=$large_later published=13 .* dropped=0$" "$scratch/large-run"
cmp "$later" "$scratch/large-restored.ppm"

for row in 80 305; do
    scanline "$first" "$row" > "$scratch/first-row"
    scanline "$later" "$row" > "$scratch/later-row"
    if cmp -s "$scratch/first-row" "$scratch/later-row"; then
        echo "Copper and Blitter showcase scanline $row did not animate" >&2
        exit 1
    fi
done
echo "Copper and Blitter showcase pixels, animation and snapshot replay at 16 and 32 MiB passed"
echo "Copper and Blitter showcase measured: scene 3 at blank $showcase_blank, scene 13 at $later_blank;" \
    "32 MiB: $large_showcase and $large_later"

# The mature renderer keeps publishing: each of two 30-vblank windows after scene thirteen adds
# at least one publication: the showcase still animates. This is a behaviour check, not a rate.
cp "$scratch/later.snap" "$scratch/cadence.snap"
"$monitor" --restore "$scratch/cadence.snap" --vblanks 30 \
    --save "$scratch/next.snap" >"$scratch/cadence-next"
next=$(sed -n 's/^Video: .* published=\([0-9][0-9]*\) .*/\1/p' "$scratch/cadence-next")
"$monitor" --restore "$scratch/next.snap" --vblanks 30 >"$scratch/cadence-last"
last=$(sed -n 's/^Video: .* published=\([0-9][0-9]*\) .*/\1/p' "$scratch/cadence-last")
test "$next" -gt 13
test "$last" -gt "$next"
echo "COPBLIT publications 30 and 60 blanks after scene 13: $next, $last"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
