#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx_identity.sh GFXDIFF MCP KERNEL DISK-TOOL SYSTEM-IMG GFXID-DIR PANE
# The LIBGFX identity check (spec/abi/libgfx-v3.md, The identity rule) and the tests of its
# harness, cons32-gfxdiff. GFXID-DIR holds the programs built from libgfx-identity/: shared, its
# variants skew, fail, blank, early, uniform and range, drawing, batch, transfers, lines,
# raster_copy, text, queue, scene and scene_small, and the twins of plan ruling N4 built from
# libg2-identity/: launch, display_g1, display_g2, drawing_g1 and drawing_g2. PANE is the pane
# suite's program.
set -eu

gfxdiff=$1
mcp=$2
kernel=$3
disk_tool=$4
system_img=$5
programs=$6
pane=$7

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "libgfx identity: $*" >&2
    exit 1
}

# identity_disk NAME: system.img with program NAME as the boot session, as libgfx_video.sh builds
# its disk.
identity_disk() {
    cp "$system_img" "$scratch/$1.img"
    "$disk_tool" "$scratch/$1.img" put "$programs/$1" /BIN/TST/GFXID
    printf 'SESSION=/BIN/TST/GFXID\n' >"$scratch/boot.cfg"
    "$disk_tool" "$scratch/$1.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
}

# diff_fails LOG LINE ARGUMENTS...: cons32-gfxdiff exits 1 and prints LINE.
diff_fails() {
    log=$scratch/$1.log
    line=$2
    shift 2
    status=0
    "$gfxdiff" "$@" >"$log" 2>&1 || status=$?
    [ "$status" -eq 1 ] || fail "cons32-gfxdiff $* exited $status, not 1: $(cat "$log")"
    grep -F -q -- "$line" "$log" || fail "cons32-gfxdiff $* did not print '$line': $(cat "$log")"
}

# Runs cons32-gfxdiff, which must exit 0, and prints its count line.
identical() {
    log=$scratch/$1.log
    shift
    "$gfxdiff" "$@" >"$log" 2>&1 || fail "cons32-gfxdiff $*: $(cat "$log")"
    tail -n 1 "$log"
}

identity_disk shared
identity_disk skew
identity_disk fail

# self_identity: two V1 machines agree at the four checkpoints of the shared program.
"$gfxdiff" --self "$kernel" "$scratch/shared.img" 4 >"$scratch/self.log" 2>&1 ||
    fail "the shared program on two V1 machines: $(cat "$scratch/self.log")"
echo "libgfx identity: self_identity passed"

# harness_sees_a_difference: the skew variant draws (7, 9) only for the machine whose answer to
# checkpoint 1 carried the flag, and without the flag the two agree.
diff_fails skew 'checkpoint 2: (7, 9) v1 f9e79f v2 e16055' \
    --self --skew-second "$kernel" "$scratch/skew.img" 4
"$gfxdiff" --self "$kernel" "$scratch/skew.img" 4 >"$scratch/skew-plain.log" 2>&1 ||
    fail "the skew variant without the flag: $(cat "$scratch/skew-plain.log")"
echo "libgfx identity: harness_sees_a_difference passed"

# harness_counts: a fifth checkpoint that the program never posts, and a program that exits 1
# after checkpoint 2, which its restart shows as checkpoint 1 posted again.
diff_fails count 'checkpoint 5: v1 posted 4758ffff, not 47580005' \
    --self "$kernel" "$scratch/shared.img" 5
diff_fails exit 'checkpoint 3: v1 posted 47580001, not 47580003' \
    --self "$kernel" "$scratch/fail.img" 4
echo "libgfx identity: harness_counts passed"

# harness_guards: a page of one colour is not compared, on two V1 machines or on a V1 and a V2
# one, unless the program posts the checkpoint as one that may be uniform. A checkpoint posted
# before the V2 frame is published is compared once it is.
identity_disk blank
identity_disk early
identity_disk uniform
diff_fails blank-self 'checkpoint 1: v1 frame is uniform, 000000' \
    --self "$kernel" "$scratch/blank.img" 5
diff_fails blank 'checkpoint 1: v1 frame is uniform, 000000' "$kernel" "$scratch/blank.img" 5
identical uniform-self --self "$kernel" "$scratch/uniform.img" 1
identical uniform "$kernel" "$scratch/uniform.img" 1
identical early "$kernel" "$scratch/early.img" 4
# A uniform checkpoint numbered 32,767 would be the end word: the program posts checkpoint 0
# instead, and the harness names it.
identity_disk range
diff_fails range 'checkpoint 1: v1 posted 47580000, not 47580001' \
    --self "$kernel" "$scratch/range.img" 4
echo "libgfx identity: harness_guards passed"

# v2_identity: each program composes the same frames on the V1 machine and on the V2 machine with
# the oracle sizes, and with the minimum sizes (ruling L4), which these programs do not strain.
for run in 'shared 4' 'drawing 8' 'batch 4' 'transfers 10' 'lines 8' 'raster_copy 3' \
    'text 6' 'queue 5'; do
    set -- $run
    [ -f "$scratch/$1.img" ] || identity_disk "$1"
    identical "$1" "$kernel" "$scratch/$1.img" "$2"
    identical "$1-minimum" --minimum "$kernel" "$scratch/$1.img" "$2"
done
echo "libgfx identity: v2_identity passed on the oracle and the minimum sizes"

# identity_scene: scenes that fit the oracle sizes. The minimum machine refuses some of them, as
# the 128 sprites of 64 x 64 on one run, so its scenes are scene_small's (ruling L4): scenes
# that it keeps resident by evicting, that it streams and that it lays out anew, and one that
# it refuses, on both sizes.
identity_disk scene
identical scene "$kernel" "$scratch/scene.img" 17
echo "libgfx identity: identity_scene passed on the oracle sizes"
identity_disk scene_small
identical scene_small "$kernel" "$scratch/scene_small.img" 25
identical scene_small-minimum --minimum "$kernel" "$scratch/scene_small.img" 25
echo "libgfx identity: identity_scene_small passed on the oracle and the minimum sizes"

# identity_display (plan ruling N4): one disk whose session, launch, runs the LIBGFX twin on the
# V1 machine and the LIBG2 twin on the V2 machine. The palette with a glyph row, a region with a
# presentation window and its key, and a Display Copper list of 48 moves compose the same.
cp "$system_img" "$scratch/display.img"
"$disk_tool" "$scratch/display.img" put "$programs/launch" /BIN/TST/GFXID
"$disk_tool" "$scratch/display.img" put "$programs/display_g1" /BIN/TST/GFXID1
"$disk_tool" "$scratch/display.img" put "$programs/display_g2" /BIN/TST/GFXID2
printf 'SESSION=/BIN/TST/GFXID\n' >"$scratch/boot.cfg"
"$disk_tool" "$scratch/display.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
identical display "$kernel" "$scratch/display.img" 3
echo "libgfx identity: identity_display passed"

# identity_drawing (plan Task 7A): the draw list's FILL, COPY, KEY, EXPAND and LINE under clips
# and logic modes, four checkpoints in each raster mode, against the same LIBGFX calls.
cp "$system_img" "$scratch/drawing2.img"
"$disk_tool" "$scratch/drawing2.img" put "$programs/launch" /BIN/TST/GFXID
"$disk_tool" "$scratch/drawing2.img" put "$programs/drawing_g1" /BIN/TST/GFXID1
"$disk_tool" "$scratch/drawing2.img" put "$programs/drawing_g2" /BIN/TST/GFXID2
"$disk_tool" "$scratch/drawing2.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
identical drawing2 "$kernel" "$scratch/drawing2.img" 8
echo "libgfx identity: identity_drawing passed"

# identity_text (plan Task 8): TEXT commands of 1, 5 and 128 glyphs, opaque and transparent,
# clipped on the left inside a glyph, opaque in XOR in two consecutive frames, after a font
# reload with a changed glyph, and one string grown and then edited in consecutive frames, so
# each atlas copy shows a change the other copy saw first, against gfx_text.
cp "$system_img" "$scratch/text2.img"
"$disk_tool" "$scratch/text2.img" put "$programs/launch" /BIN/TST/GFXID
"$disk_tool" "$scratch/text2.img" put "$programs/text_g1" /BIN/TST/GFXID1
"$disk_tool" "$scratch/text2.img" put "$programs/text_g2" /BIN/TST/GFXID2
"$disk_tool" "$scratch/text2.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
identical text2 "$kernel" "$scratch/text2.img" 9
echo "libgfx identity: identity_text passed"

# no_blitwait: no program that runs on the V2 machine calls the kernel's BlitWait, which has no
# event to wait for there (spec/abi/libgfx-v3.md, The queue): the identity programs, the V2
# probes and the V1 suite's probes, some of which the V2 run selects.
here=$(dirname "$0")
if grep -l 'BlitWait *(' "$here"/libgfx-identity/*.c "$here"/libgfx-v2/*.c "$here"/libgfx/*.c \
    >"$scratch/blitwait.txt"; then
    fail "BlitWait is called in a program for the V2 machine: $(tr '\n' ' ' <"$scratch/blitwait.txt")"
fi
echo "libgfx identity: no_blitwait passed"

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"identity-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000
# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

session_device() {
    start "device-$1" 1000
    call video_inspect
    finish
    jq -e -s --argjson device "$1" 'map(select(.id == 2001))[0].result.structuredContent.device == $device' \
        "$out" >/dev/null || fail "video_inspect with GRAPHICS_ARGS '${GRAPHICS_ARGS:-}': $(cat "$out")"
}

session_device 1
GRAPHICS_ARGS='--graphics v2'
session_device 2
unset GRAPHICS_ARGS
GRAPHICS_ARGS='--graphics v2' sh "$(dirname "$0")/libgfx_pane.sh" "$mcp" "$kernel" "$disk_tool" \
    "$system_img" "$pane"
echo "libgfx identity: session_args passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
