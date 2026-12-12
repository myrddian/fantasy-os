#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: graphics_claim_v2.sh MCP KERNEL.c32n SYSTEM-IMG
# The kernel's graphics claim on a Graphics V2 machine (peripherals v14 §Stopping): a claim's
# end, a borrow, a borrower's return and the hold key write no retired V1 register, so no task
# traps and the kernel runs on. /BIN/TST/V2CLAIM (tests/kernel/programs/v2claim.c) sets
# GFX_CONTROL to 2 after each claim; the release that follows leaves it 1, STOP set and ONCE clear.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"graphics-claim-v2-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000
LEND_CLOCKS=30000000 # the claim, two borrows and the return of the first
HOLD_CLOCKS=20000000 # the hold key, the borrower's end and the lender's last lines
GRAPHICS_ARGS='--graphics v2'

KEY_PRESS=16842752 # 01010000: a key event, pressed
KEY_RELEASE=16777216
LCTRL=224
LALT=226
F12=69

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

v2_state() {
    jq -s -c "map(select(.id == 2000 + $1))[0].result.structuredContent | {device, v2}" "$out"
}

# A claim's end: the program exits holding the screen, twice, so the second claim proves the
# first was released and the shell runs on.
start claim
cmd 'run /BIN/TST/V2CLAIM'
cmd 'run /BIN/TST/V2CLAIM'
call video_inspect
finish
expect_lines 2 '/> run /BIN/TST/V2CLAIM' '/>' 'V2CLAIM claim 0 control 2' 'exit 0'
jq -e -s 'map(select(.id == 2001))[0].result.structuredContent |
    .device == 2 and .v2.control == 1' "$out" >/dev/null ||
    fail "video state after a claim's end: $(v2_state 1)"
echo "graphics claim v2: a claim's end released the screen"

# Lending: a borrower that returns the screen, then one the hold key ends with the no-space flag,
# since it never called GraphicsRestores(1) (kernel v9 §The hold, owner decision D3); GraphicsResume
# then finds no hold. Each return publishes the lender's bind frame, whose start leaves
# GFX_CONTROL STOP | ONCE, 3.
start lend
keys 'run /BIN/TST/V2CLAIM lend\n'
clocks "$LEND_CLOCKS"
push $((KEY_PRESS + LCTRL))
push $((KEY_PRESS + LALT))
push $((KEY_PRESS + F12))
push $((KEY_RELEASE + F12))
push $((KEY_RELEASE + LALT))
push $((KEY_RELEASE + LCTRL))
clocks "$HOLD_CLOCKS"
screen
call video_inspect
finish
expect_lines 1 '/> run /BIN/TST/V2CLAIM lend' '/>' 'V2CLAIM claim 0 control 2' 'V2CLAIM lend 0' \
    'V2CLAIM lent 1' 'V2CLAIM returned 1' 'V2CLAIM child 5 control 3' 'V2CLAIM lent 1' \
    'V2CLAIM waiting' 'V2CLAIM held 1' 'V2CLAIM resume -4 control 3' 'V2CLAIM ended -1' 'exit 0'
jq -e -s 'map(select(.id == 2001))[0].result.structuredContent |
    .device == 2 and .v2.control == 1' "$out" >/dev/null ||
    fail "video state after the lender's end: $(v2_state 1)"
echo "graphics claim v2: lending, the return and the hold key passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
