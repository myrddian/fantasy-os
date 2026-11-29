#!/bin/sh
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
# published scene three, at whatever blank that is, and again at scene thirteen. Each step runs one
# blank from the previous step's snapshot, so the search costs one boot. A frame's content depends
# only on how many scenes have been published, not on the blank.
SEARCH_FROM=60 # scene three: after blank 100 before ADR 0034, blank 77 with it
SEARCH_LIMIT=600

# wait_published SCENES SNAPSHOT FRAME [OPTION...]: boots, or resumes from SNAPSHOT when it exists,
# and steps until the demo has published SCENES scenes, at most SEARCH_LIMIT blanks. Leaves that
# blank's frame in FRAME and its state in SNAPSHOT, and sets found_blank.
wait_published() {
    scenes=$1
    state=$2
    image=$3
    shift 3
    if [ ! -f "$state" ]; then
        "$monitor" --native "$demo" --disk "$disk" --vblanks "$SEARCH_FROM" --save "$state" "$@" \
            > "$scratch/run"
    fi
    while :; do
        "$monitor" "$@" --restore "$state" --vblanks 1 --save "$state.next" --frame "$image" \
            > "$scratch/run"
        mv "$state.next" "$state"
        found_blank=$(sed -n 's/^Video: frames=\([0-9][0-9]*\) .*/\1/p' "$scratch/run")
        published=$(sed -n 's/^Video: .* published=\([0-9][0-9]*\) .*/\1/p' "$scratch/run")
        grep -Eq "^Video: .* render_edges=(0|2753) .* dropped=0$" "$scratch/run"
        if [ "$published" -ge "$scenes" ]; then
            test "$published" -eq "$scenes"
            return 0
        fi
        if [ "$found_blank" -ge "$SEARCH_LIMIT" ]; then
            echo "Copper and Blitter showcase published $published of $scenes scenes" >&2
            exit 1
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
# the same frames, and a 32 MiB snapshot replays them. The blank of each scene is measured there
# too, since boot and render timing need not match 16 MiB edge for edge.
wait_published 3 "$scratch/large.snap" "$scratch/large.ppm" --ram-mib 32
cmp "$first" "$scratch/large.ppm"
wait_published 13 "$scratch/large.snap" "$scratch/large-restored.ppm" --ram-mib 32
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
echo "Copper and Blitter showcase measured: scene 3 at blank $showcase_blank, scene 13 at $later_blank"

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
