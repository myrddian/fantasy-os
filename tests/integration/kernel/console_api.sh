#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: console_api.sh MCP KERNEL.c32n SYSTEM-IMG
# The input and console calls of programs on the real kernel (spec/abi/kernel-v1.md#console-input
# and #console-output), driven through the shell: EVENTS reads key and character events with
# GetEvent and a character with GetChar from one queue, and SCREEN places text with the console
# calls.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"console-api-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# Session 1: a press of Return (SDL scancode 40), the character a, its release and the
# character b. GetEvent takes the press and the a in order, and GetChar skips the release.
start events
keys 'run /BIN/TST/EVENTS\n'
clocks "$STEP_CLOCKS"
push $((0x01010028))
keys 'a'
push $((0x01000028))
keys 'b'
clocks "$STEP_CLOCKS"
screen
finish

expect_lines 1 '/> run /BIN/TST/EVENTS' '/>' "EVENTS 01010028 07000061 00000062" "exit 0"

# Session 2: SCREEN clears the screen, so its rows are the whole screen, and the cells off the
# screen are not written.
start screen
cmd 'run /BIN/TST/SCREEN'
finish

z_row="$(printf '%79s' '')Z"
jq -e -s --arg z "$z_row" '(map(select(.id == 1001))[0].result.structuredContent.lines) as $l |
    $l[0:10] == ["", "", "", "", "", "          X", "", "   here 80 30 1f", "exit 0", "/>"] and
    $l[29] == $z and all($l[10:29][]; . == "")' "$out" >/dev/null ||
    fail "SCREEN: $(jq -s -c 'map(select(.id == 1001))' "$out")"

echo "console api: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
