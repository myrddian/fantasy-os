#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: lend.sh MCP KERNEL.c32n SYSTEM-IMG [direct]
# Screen lending, the hold key and GraphicsResume (spec/abi/kernel-v6.md#lending-the-screen) on
# the real kernel through MCP. /BIN/TST/LENDER (tests/kernel/programs/lender.c), run from SHELL,
# lends its screen to a borrower thread. The test pushes Ctrl+Alt+F12 with input_push, MCP
# task_list then shows the borrower held, and a key lets the lender resume it. The borrower
# draws on both buffered pages, or with "direct" on the direct store. The last line's save and
# restore edges are measurements, reported and never checked (owner rule).
set -eu

mcp=$1
kernel=$2
system_img=$3
mode=${4:-buffered}
args=
[ "$mode" = direct ] && args=' direct'
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lend-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=60000000   # boot, the mount, the session and loading /BIN/SHELL
STEP_CLOCKS=5000000    # one command
LEND_CLOCKS=30000000   # LENDER up to the borrower's first fill
HOLD_CLOCKS=20000000   # the hold's save, about 6.3 M edges, and the held line
RESUME_CLOCKS=30000000 # the restore, the borrower's checks and the end

KEY_PRESS=16842752 # 01010000: a key event, pressed
KEY_RELEASE=16777216
LCTRL=224
LALT=226
F12=69

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

result() {
    jq -c -s "map(select(.id == 2000 + $1))[0].result.structuredContent" "$out"
}

start lend
cmd "run /BIN/TST/LENDER$args" "$LEND_CLOCKS"
push $((KEY_PRESS + LCTRL))
push $((KEY_PRESS + LALT))
push $((KEY_PRESS + F12))
push $((KEY_RELEASE + F12))
push $((KEY_RELEASE + LALT))
push $((KEY_RELEASE + LCTRL))
clocks "$HOLD_CLOCKS"
screen
call task_list
keys 'r'
clocks "$RESUME_CLOCKS"
screen
finish

result 1 | jq -e '.tasks | map(select(.name == "borrower"))[0].state == "held"' >/dev/null ||
    fail "task_list does not show the borrower held: $(result 1)"
expect_lines 2 "/> run /BIN/TST/LENDER$args" 'LENDER held 1 state 5 frozen 1 key 1' \
    'LENDER lent 1' 'LENDER waiting'
expect 3 'LENDER held 1 state 5 frozen 1 key 1' '
    .[0:2] == ["LENDER resume 0 restored 1", "LENDER child 7 pages 1"] and
    (.[2] | startswith("LENDER edges save ")) and .[3:5] == ["exit 0", "/>"]'
edges=$(jq -r -s 'map(select(.id == 1003))[0].result.structuredContent.lines[]' "$out" |
    grep '^LENDER edges ' || true)
echo "lend: lending, the hold key and GraphicsResume passed, $mode (${edges#LENDER }, measured)"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
