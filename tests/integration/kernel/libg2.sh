#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libg2.sh MCP KERNEL DISK-TOOL SYSTEM-V2-IMG SESSION LIBRARY SYMBOLS BOTH FRAMES
# LIBG2, the V2 graphics library (spec/abi/libg2-v1.md). LIBRARY is build/libg2.o, read with
# SYMBOLS (build/ld-symbols) for its names. SESSION is the session probe
# (tests/integration/kernel/libg2/session.c), run on a V1 machine and on a V2 machine with the
# oracle sizes. BOTH is the program linked with both libraries, which only has to exist. FRAMES
# is the frames probe (tests/integration/kernel/libg2/frames.c).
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
"$symbols" "$library" >"$scratch/syms" || fail "cannot read $library"
others=$(awk '$2 == "G" && $3 != "UND" && $5 !~ /^g2_/ { print $5 }' "$scratch/syms" | tr '\n' ' ')
[ -z "$others" ] || fail "libg2.o exports names outside g2_: $others"
for name in g2_open g2_close g2_caps g2_frame_wait g2_frame_status; do
    awk -v name="$name" '$2 == "G" && $3 != "UND" && $5 == name { found = 1 } END { exit !found }' \
        "$scratch/syms" || fail "libg2.o does not export $name"
done
imports=$(awk '$3 == "UND" && $5 ~ /^gfx/ { print $5 }' "$scratch/syms" | tr '\n' ' ')
[ -z "$imports" ] || fail "libg2.o needs LIBGFX names: $imports"
# both_libraries: the program linked with LIBGFX and LIBG2 exists. Its run is pending until the
# kernel exports GraphicsOwned (plan Task 12).
[ -s "$both" ] || fail "the program linked with both libraries is missing"
echo "libg2: the object exports only g2_ names and links beside LIBGFX (both_libraries run pending)"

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
finish "$scratch/v2.img"
expect_lines 1 '/> run /BIN/TST/G2SESS' '/>' 'LIBG2 session checks passed' 'exit 0'
expect_lines 2 '/> run /BIN/TST/G2SESS 640' '/>' 'LIBG2 session checks passed' 'exit 0'
expect_lines 3 '/> run /BIN/TST/G2SESS irq' '/>' 'LIBG2 session checks passed' 'exit 0'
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

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
