#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libg2.sh MCP KERNEL DISK-TOOL SYSTEM-V2-IMG SESSION LIBRARY SYMBOLS BOTH FRAMES DISPLAY
#                 FONT CC MONITOR ASSETS RAW LIST PASSES PASSES-DEBUG RELEASE DEBUG-LIBRARY TEXT
# LIBG2, the V2 graphics library (spec/abi/libg2-v1.md). LIBRARY is build/libg2.o, read with
# SYMBOLS (build/ld-symbols) for its names. SESSION is the session probe
# (tests/integration/kernel/libg2/session.c), run on a V1 machine and on a V2 machine with the
# oracle sizes. BOTH is the program linked with both libraries, which only has to exist. FRAMES
# is the frames probe (tests/integration/kernel/libg2/frames.c), DISPLAY the palette and display
# probe (libg2/display.c), FONT build/font8x16.bin and CC build/cons32cc. ASSETS is the asset
# probe (libg2/assets.c), run as the boot session under MONITOR (build/cons32-monitor), which
# saves a snapshot for its VRAM. RAW is the raw list mode probe (libg2/raw.c), run the same way
# with the monitor's last frame for its picture, and so is LIST, the draw list probe
# (libg2/list.c), linked with the debug build. PASSES is the passes and incremental writes probe
# (libg2/passes.c), run as the boot session, and PASSES-DEBUG the same probe on the debug build.
# RELEASE is the release build's refusal probe (libg2/release.c). DEBUG-LIBRARY is
# build/libg2-debug.o, checked for the same exports as LIBRARY. TEXT is the text and atlas probe
# (libg2/text.c) on the debug build.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
session=$5
library=$6
symbols=$7
both=$8
frames=$9
display=${10}
font=${11}
cc=${12}
monitor=${13}
assets=${14}
raw=${15}
list=${16}
passes=${17}
passes_debug=${18}
release=${19}
debug_library=${20}
text=${21}

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libg2-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# exports_only_g2: the library exports the g2_ calls and nothing else, and needs no LIBGFX name:
# the host seam closes every name the shared V2 driver objects call (design ruling V10). What
# it imports is libc's and the kernel's.
for object in "$library" "$debug_library"; do
    "$symbols" "$object" >"$scratch/syms" || fail "cannot read $object"
    others=$(awk '$2 == "G" && $3 != "UND" && $5 !~ /^g2_/ { print $5 }' "$scratch/syms" |
        tr '\n' ' ')
    [ -z "$others" ] || fail "$object exports names outside g2_: $others"
    for name in g2_open g2_close g2_caps g2_submit g2_list_init g2_list_measure g2_frame_wait \
        g2_frame_status g2_palette_set g2_palette_get g2_present g2_region_set g2_glyphs \
        g2_glyph_cells g2_glyph_rows g2_glyph_move g2_glyph_load g2_glyph_read g2_font_read \
        g2_copper_commit g2_copper_disable g2_asset_alloc g2_asset_free g2_asset_info \
        g2_asset_upload g2_asset_surface g2_raw_begin g2_raw_words g2_raw_slot g2_raw_commit \
        g2_raw_result g2_raw_stop g2_raw_end g2_text_atlas g2_font_reload g2_restore; do
        awk -v name="$name" \
            '$2 == "G" && $3 != "UND" && $5 == name { found = 1 } END { exit !found }' \
            "$scratch/syms" || fail "$object does not export $name"
    done
    imports=$(awk '$3 == "UND" && $5 ~ /^gfx/ { print $5 }' "$scratch/syms" | tr '\n' ' ')
    [ -z "$imports" ] || fail "$object needs LIBGFX names: $imports"
done
# both_libraries: the program linked with LIBGFX and LIBG2 exists; its run is on the V2 machine.
[ -s "$both" ] || fail "the program linked with both libraries is missing"
echo "libg2: the object exports only g2_ names and links beside LIBGFX"

# v2_library_on_v1: on a V1 machine the open is refused and nothing is claimed or written.
cp "$system_img" "$scratch/v1.img"
"$disk_tool" "$scratch/v1.img" put "$session" /BIN/TST/G2SESS
start v1
cmd 'run /BIN/TST/G2SESS' 100000000
finish "$scratch/v1.img"
expect_lines 1 '/> run /BIN/TST/G2SESS' '/>' 'LIBG2 session checks passed' 'exit 0'
echo "libg2: the V2 library on a V1 machine passed"

# The V2 machine with the oracle sizes. The default run is its first graphics program.
GRAPHICS_ARGS='--graphics v2 --tram-input-kib 512 --tram-map-kib 64'
cp "$system_img" "$scratch/v2.img"
"$disk_tool" "$scratch/v2.img" put "$session" /BIN/TST/G2SESS
"$disk_tool" "$scratch/v2.img" put "$both" /BIN/TST/G2BOTH
start v2
keys 'run /BIN/TST/G2SESS\n'
clocks 100000000
call video_inspect
call mailbox_send '{"word":1196949505}'
clocks 50000000
screen
keys 'run /BIN/TST/G2SESS 640\n'
clocks 100000000
call video_inspect
call mailbox_send '{"word":1196949506}'
clocks 50000000
screen
cmd 'run /BIN/TST/G2SESS irq' 100000000
cmd 'run /BIN/TST/G2BOTH' 100000000
finish "$scratch/v2.img"
expect_lines 1 '/> run /BIN/TST/G2SESS' '/>' 'LIBG2 session checks passed' 'exit 0'
expect_lines 2 '/> run /BIN/TST/G2SESS 640' '/>' 'LIBG2 session checks passed' 'exit 0'
expect_lines 3 '/> run /BIN/TST/G2SESS irq' '/>' 'LIBG2 session checks passed' 'exit 0'
# both_libraries' run: after gfx_open, the task owns graphics by GraphicsOwned, so g2_open is BUSY.
expect_lines 4 '/> run /BIN/TST/G2BOTH' '/>' 'LIBG2 both: g2_open -6' 'exit 0'
page() {
    jq -r -s --argjson id "$1" 'map(select(.id == $id))[0].result.structuredContent |
        "\(.device) \(.v2.raster_page)"' "$out"
}
case $(page 2001) in
    "2 0" | "2 786432") ;;
    *) fail "open_close's display page: $(page 2001)" ;;
esac
case $(page 2003) in
    "2 2228224" | "2 3014656") ;;
    *) fail "open_640's display page: $(page 2003)" ;;
esac
echo "libg2: open_close, open_640 and close_irq_off passed"

# The frames probe: one_frame, pipeline_60hz, pending_span_closed, status_words, wait_results,
# slot_wait_busy and lease_refused in one session, which the release ends; then guard_refuses.
cp "$system_img" "$scratch/frames.img"
"$disk_tool" "$scratch/frames.img" put "$frames" /BIN/TST/G2FRAME
start frames
cmd 'run /BIN/TST/G2FRAME' 150000000
cmd 'run /BIN/TST/G2FRAME guard' 60000000
finish "$scratch/frames.img"
expect_lines 1 '/> run /BIN/TST/G2FRAME' '/>' 'LIBG2 frame checks passed' 'exit 0'
expect_lines 2 '/> run /BIN/TST/G2FRAME guard' '/>' 'LIBG2 frame checks passed' 'exit 0'
echo "libg2: frames, fences and waits passed"

# values_header: <cons32_gfx.h> and <cons32_g2.h> give the value macros the same values, from
# cons32_gfx_values.h (Stage 8 ruling K19).
includes=$(dirname "$0")/../../../compiler/runtime/include
for header in cons32_gfx cons32_g2; do
    printf '#include <%s.h>\n' "$header" >"$scratch/$header.c"
    printf 'move=CONS32_COPPER_MOVE(767, CONS32_COPPER_SCENE_RGB(255))\n' >>"$scratch/$header.c"
    printf 'xy=CONS32_PACK_XY(-4, 2) region=CONS32_COPPER_REGION(15, 3)\n' >>"$scratch/$header.c"
    printf 'glyph=CONS32_COPPER_GLYPH_ORIGIN key=CONS32_COPPER_PRESENT_KEY\n' >>"$scratch/$header.c"
    "$cc" -E -I "$includes" -o "$scratch/$header.i" "$scratch/$header.c" ||
        fail "cannot preprocess $header.h"
    grep -E '^(move|xy|glyph) =' "$scratch/$header.i" >"$scratch/$header.values"
    values=$scratch/$header.values
    ! grep -q CONS32_ "$values" || fail "$header.h leaves a macro: $(cat "$values")"
done
values=$scratch/cons32_g2.values
[ "$(wc -l <"$values")" -eq 3 ] || fail "values_header: $(cat "$values")"
cmp -s "$scratch/cons32_gfx.values" "$values" ||
    fail "the two headers' values differ: $(cat "$scratch/cons32_gfx.values" "$values")"
echo "libg2: values_header passed"

# The palette and display calls: palette, present, region, glyphs, copper_latch, lent and reads.
cp "$system_img" "$scratch/display.img"
"$disk_tool" "$scratch/display.img" put "$display" /BIN/TST/G2DISP
"$disk_tool" "$scratch/display.img" write "$font" /BIN/TST/FONT.BIN
start display
cmd 'run /BIN/TST/G2DISP' 150000000
finish "$scratch/display.img"
expect_lines 1 '/> run /BIN/TST/G2DISP' '/>' 'LIBG2 display checks passed' 'exit 0'
echo "libg2: palette and display calls passed"

# The assets: asset_heap, asset_page, surface_rules, upload_lock with free_busy, upload_guard and
# upload_and_read, as the boot session. The host reads upload_and_read's 4,100 bytes back from
# VRAM, the last section of a snapshot (spec/snapshots/format-v19.md), at 800000.
VRAM_BYTES=16777216
cp "$system_img" "$scratch/assets.img"
"$disk_tool" "$scratch/assets.img" put "$assets" /BIN/TST/G2ASSET
printf 'SESSION=/BIN/TST/G2ASSET\n' >"$scratch/boot.cfg"
"$disk_tool" "$scratch/assets.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
"$monitor" --native "$kernel" --disk "$scratch/assets.img" --disk-volatile --graphics v2 \
    --tram-input-kib 512 --tram-map-kib 64 --vblanks 300 --save "$scratch/assets.c32s" \
    --text "$scratch/assets.txt" >"$scratch/assets.log" ||
    fail "cons32-monitor failed: $(cat "$scratch/assets.log")"
grep -F -q 'LIBG2 asset checks passed' "$scratch/assets.txt" ||
    fail "the asset probe did not pass: $(grep -v '^ *$' "$scratch/assets.txt")"
snapshot_bytes=$(wc -c <"$scratch/assets.c32s" | tr -d '[:space:]')
read_vram=$(od -An -v -tx1 -j "$((snapshot_bytes - VRAM_BYTES + 0x800000))" -N 4100 \
    "$scratch/assets.c32s" | tr -d '[:space:]')
expected=$(awk 'BEGIN {
    for (i = 0; i < 4100; i++) printf "%02x", (3 + 7 * i + int(i / 256)) % 256
}')
[ "$read_vram" = "$expected" ] || fail "upload_and_read: the asset at 800000 differs"
echo "libg2: asset heap, pages, surfaces, uploads, locks, guards and frees passed"

# Raw list mode: raw_once, raw_repeat with raw_refused, the upload waits' bounds, raw_irq_off and
# raw_gates, as the boot session. raw_once's fill of palette entry 2A (12AB34) is the 16 x 16
# square at (0, 0) of the monitor's last frame; nothing flips the raster after it.
cp "$system_img" "$scratch/raw.img"
"$disk_tool" "$scratch/raw.img" put "$raw" /BIN/TST/G2RAW
printf 'SESSION=/BIN/TST/G2RAW\n' >"$scratch/boot.cfg"
"$disk_tool" "$scratch/raw.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
"$monitor" --native "$kernel" --disk "$scratch/raw.img" --disk-volatile --graphics v2 \
    --tram-input-kib 512 --tram-map-kib 64 --vblanks 600 --frame "$scratch/raw.ppm" \
    --text "$scratch/raw.txt" >"$scratch/raw.log" ||
    fail "cons32-monitor failed: $(cat "$scratch/raw.log")"
grep -F -q 'LIBG2 raw checks passed' "$scratch/raw.txt" ||
    fail "the raw probe did not pass: $(grep -v '^ *$' "$scratch/raw.txt")"
pixel() {
    od -An -tx1 -j "$((16 + 3 * (1024 * $2 + $1)))" -N 3 "$scratch/raw.ppm" | tr -d '[:space:]'
}
[ "$(pixel 0 0)" = 12ab34 ] && [ "$(pixel 15 15)" = 12ab34 ] && [ "$(pixel 16 0)" != 12ab34 ] ||
    fail "raw_once: the fill is not on screen: $(pixel 0 0) $(pixel 15 15) $(pixel 16 0)"
echo "libg2: raw list mode passed"

# The draw list: list_rules, list_changed, walk_bound, sixty_hertz and front_source, as the boot session.
# front_source's last picture is the page of entry 1 (1144AA) with a 100 x 100 square of entry
# 2A (EE8811) at (200, 200), copied from the front page 16 right and 8 down over a page of entry
# 3 (55CC22).
cp "$system_img" "$scratch/list.img"
"$disk_tool" "$scratch/list.img" put "$list" /BIN/TST/G2LIST
printf 'SESSION=/BIN/TST/G2LIST\n' >"$scratch/boot.cfg"
"$disk_tool" "$scratch/list.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
"$monitor" --native "$kernel" --disk "$scratch/list.img" --disk-volatile --graphics v2 \
    --tram-input-kib 512 --tram-map-kib 64 --vblanks 900 --frame "$scratch/list.ppm" \
    --text "$scratch/list.txt" >"$scratch/list.log" ||
    fail "cons32-monitor failed: $(cat "$scratch/list.log")"
grep -F -q 'LIBG2 list checks passed' "$scratch/list.txt" ||
    fail "the list probe did not pass: $(grep -v '^ *$' "$scratch/list.txt")"
list_pixel() {
    od -An -tx1 -j "$((16 + 3 * (1024 * $2 + $1)))" -N 3 "$scratch/list.ppm" | tr -d '[:space:]'
}
for sample in '0 0 55cc22' '1023 7 55cc22' '15 767 55cc22' '16 8 1144aa' '215 208 1144aa' \
    '216 208 ee8811' '315 307 ee8811' '316 307 1144aa' '1023 767 1144aa'; do
    set -- $sample
    [ "$(list_pixel "$1" "$2")" = "$3" ] ||
        fail "front_source: pixel ($1, $2) is $(list_pixel "$1" "$2"), not $3"
done
echo "libg2: the draw list passed"

# boot_probe NAME PROGRAM PASSED VBLANKS: PROGRAM as the boot session, which must print PASSED.
boot_probe() {
    cp "$system_img" "$scratch/$1.img"
    "$disk_tool" "$scratch/$1.img" put "$2" /BIN/TST/G2PROBE
    printf 'SESSION=/BIN/TST/G2PROBE\n' >"$scratch/boot.cfg"
    "$disk_tool" "$scratch/$1.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
    "$monitor" --native "$kernel" --disk "$scratch/$1.img" --disk-volatile --graphics v2 \
        --tram-input-kib 512 --tram-map-kib 64 --vblanks "$4" \
        --text "$scratch/$1.txt" >"$scratch/$1.log" ||
        fail "cons32-monitor failed: $(cat "$scratch/$1.log")"
    grep -F -q "$3" "$scratch/$1.txt" ||
        fail "the $1 probe did not pass: $(grep -v '^ *$' "$scratch/$1.txt")"
}

# Passes, incremental writes and the submit flags: whole_or_nothing, pass_limits, incremental,
# history_free, shadow_invalidated, submit_irq_off and submit_wait, as the boot session, on the
# release build and on the debug build.
boot_probe passes "$passes" 'LIBG2 passes checks passed' 3000
boot_probe passes-debug "$passes_debug" 'LIBG2 passes checks passed' 3000
echo "libg2: passes, incremental writes and the submit flags passed (release and debug)"

# The release build: release_refusal and release_cycle.
boot_probe release "$release" 'LIBG2 release checks passed' 600
echo "libg2: the release build's refusals passed"

# Text and the atlas: atlas_limits, many_texts_one_surface, text_grows, two_copies,
# untouched_glyphs_seen and text_irq_off, as the boot session.
boot_probe text "$text" 'LIBG2 text checks passed' 1500
echo "libg2: text commands and the atlas passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
