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
    grep -Eq "^Video: frames=$blank published=[1-9][0-9]* render_edges=2753 .* dropped=0$" "$scratch/run"
}

published_at() {
    sed -n "s/^Video: frames=$1 published=\([0-9][0-9]*\) render_edges=2753 .* dropped=0$/\1/p" "$2"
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

# The compiled demo publishes scene three at this blank in both RAM configurations. The kernel's
# virtual consoles (ADR 0027) boot it 13 blanks later than the native v6 kernel alone did: the boot
# stage checks the kernel's larger code, which the ring grids and the row-by-row presenter grew.
showcase_blank=225
replay_blanks=20
later_blank=$((showcase_blank + replay_blanks))
showcase_clock=$(((showcase_blank * 16000000 + 59) / 60))
first="$scratch/first.ppm"
if [ -n "$desktop" ]; then
    boot_frame "$showcase_blank" "$first"
    test "$(published_at "$showcase_blank" "$scratch/run")" -eq 3
    check_showcase "$first"
    SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$desktop" --once --disk "$disk" \
        --vblanks "$showcase_blank" --frame "$scratch/desktop.ppm" "$demo" > "$scratch/desktop-run"
    grep -q "^Presented 640 x 480 framebuffer at clock $showcase_clock$" "$scratch/desktop-run"
    cmp "$first" "$scratch/desktop.ppm"
    echo "Copper and Blitter showcase monitor and SDL frames match at vblank $showcase_blank"
    exit 0
fi

snapshot="$scratch/showcase.snap"
later="$scratch/later.ppm"
boot_frame "$showcase_blank" "$first" --save "$snapshot"
test "$(published_at "$showcase_blank" "$scratch/run")" -eq 3
check_showcase "$first"
boot_frame "$later_blank" "$later"
test "$(published_at "$later_blank" "$scratch/run")" -eq 13
test "$(cksum <"$later")" = "4026297840 921615"
"$monitor" --restore "$snapshot" --vblanks "$replay_blanks" --frame "$scratch/restored.ppm" > "$scratch/restored-run"
grep -Eq "^Video: frames=$later_blank published=[1-9][0-9]* .* dropped=0$" "$scratch/restored-run"
cmp "$later" "$scratch/restored.ppm"

# Graphics memory is in the F01xxxxx window, so 32 MiB of RAM, with the kernel at its top, presents
# the same frames, and a 32 MiB snapshot replays them.
boot_frame "$showcase_blank" "$scratch/large.ppm" --ram-mib 32 --save "$scratch/large.snap"
cmp "$first" "$scratch/large.ppm"
"$monitor" --ram-mib 32 --restore "$scratch/large.snap" --vblanks "$replay_blanks" \
    --frame "$scratch/large-restored.ppm" > "$scratch/large-run"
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

# Measure the mature renderer over two 30-vblank windows.
boot_frame 254 "$scratch/cadence.ppm" --save "$scratch/cadence.snap"
base=$(published_at 254 "$scratch/run")
"$monitor" --restore "$scratch/cadence.snap" --vblanks 30 \
    --save "$scratch/next.snap" >"$scratch/cadence-next"
next=$(published_at 284 "$scratch/cadence-next")
"$monitor" --restore "$scratch/next.snap" --vblanks 30 >"$scratch/cadence-last"
last=$(published_at 314 "$scratch/cadence-last")
test "$((next - base))" -ge 10
test "$((last - next))" -ge 10
echo "COPBLIT publications at blanks 254, 284 and 314: $base, $next, $last"
