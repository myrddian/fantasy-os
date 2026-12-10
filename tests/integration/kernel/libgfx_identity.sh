#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx_identity.sh GFXDIFF MCP KERNEL DISK-TOOL SYSTEM-IMG GFXID-DIR PANE
# The LIBGFX identity check (spec/abi/libgfx-v3.md, The identity rule) and the tests of its
# harness, cons32-gfxdiff. GFXID-DIR holds the programs built from libgfx-identity/: shared and
# its two variants skew and fail. PANE is the pane suite's program.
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

# v2_identity: the shared program on the oracle sizes. Until the V2 driver opens (ruling L12) the
# V2 machine misses checkpoint 1 and the harness prints the program's refusal.
diff_fails v2 'v2 console: GFXID shared: gfx_open refused with status' \
    "$kernel" "$scratch/shared.img" 4
grep -F -q 'checkpoint 1: v2 did not post 47580001' "$scratch/v2.log" ||
    fail "the V2 refusal was not reported at checkpoint 1: $(cat "$scratch/v2.log")"
echo "libgfx identity: v2_identity reports the interim refusal (ruling L12)"

# session_args: GRAPHICS_ARGS reaches cons32-mcp through session.sh's finish, and unset it
# leaves the machine V1.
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
