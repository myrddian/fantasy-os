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

boot_frame() {
    blank=$1
    frame=$2
    shift 2
    "$monitor" --native "$demo" --disk "$disk" --vblanks "$blank" --frame "$frame" \
        "$@" > "$scratch/run"
    grep -Eq "^Video: frames=$blank published=[1-9][0-9]* .* dropped=0$" "$scratch/run"
}

check_showcase() {
    test "$(wc -c < "$1" | tr -d '[:space:]')" = 921615
    test "$(hex_bytes "$1" 0 15)" = 50360a363430203438300a3235350a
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

# The kernel v2 boot stage relocates the kernel before KernelMain starts COPBLIT, which links the C
# library, so the showcase frame checked below is presented at vblank 97 and the animated one at
# vblank 127. COPBLIT starts a little later at 32 MiB than at 16, so at every third vblank of the
# range, 93, 96 and 99 with today's disk and C library, the two sizes show different animation
# steps. If loading moves again, find the new showcase vblank by running the monitor with
# --vblanks N --frame for N upward from 90, at 16 and at 32 MiB, and taking one in the middle of
# the first range whose frame passes check_showcase and is the same at both sizes; the later frame
# stays 30 vblanks after it.
first="$scratch/first.ppm"
if [ -n "$desktop" ]; then
    boot_frame 97 "$first"
    SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$desktop" --once --disk "$disk" \
        --vblanks 97 --frame "$scratch/desktop.ppm" "$demo" > "$scratch/desktop-run"
    grep -q '^Presented 640 x 480 framebuffer at clock 25866667$' "$scratch/desktop-run"
    cmp "$first" "$scratch/desktop.ppm"
    echo "Copper and Blitter showcase monitor and SDL frames match at vblank 97"
    exit 0
fi

snapshot="$scratch/showcase.snap"
later="$scratch/later.ppm"
boot_frame 97 "$first" --save "$snapshot"
check_showcase "$first"
boot_frame 127 "$later"
"$monitor" --restore "$snapshot" --vblanks 30 --frame "$scratch/restored.ppm" > "$scratch/restored-run"
grep -Eq '^Video: frames=127 published=[1-9][0-9]* .* dropped=0$' "$scratch/restored-run"
cmp "$later" "$scratch/restored.ppm"

# Graphics memory is in the F01xxxxx window, so 32 MiB of RAM, with the kernel at its top, presents
# the same frames, and a 32 MiB snapshot replays them.
boot_frame 97 "$scratch/large.ppm" --ram-mib 32 --save "$scratch/large.snap"
cmp "$first" "$scratch/large.ppm"
"$monitor" --ram-mib 32 --restore "$scratch/large.snap" --vblanks 30 --frame "$scratch/large-restored.ppm" \
    > "$scratch/large-run"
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
