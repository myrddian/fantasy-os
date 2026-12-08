#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: vcon.sh MCP KERNEL.c32n SYSTEM-IMG
# Virtual consoles (docs/adr/0027-virtual-consoles.md, spec/abi/kernel-v5.md#virtual-consoles) on
# the real kernel through MCP, from SHELL on the system console. The rescue key, Ctrl+Alt+F1 sent
# as key events with input_push, shows the system console: with it already shown the screen is
# repainted from its grid, unchanged, and the keys reach SHELL's line as nothing, so a command
# typed around them still runs. Then /BIN/TST/VCON (tests/kernel/programs/vcon.c) exercises the
# console calls: its LS listing goes to a console of its own, not SHELL's screen, until it shows
# that console, and the rescue key brings SHELL's screen back, with text RAM equal to its grid.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"vcon-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000  # one command
KEY_CLOCKS=1000000   # SHELL taking a few events
VCON_CLOCKS=40000000 # VCON up to its wait for z: it runs LS and MORE and waits for tasks

# key SCANCODE PRESSED: a key event word for the SDL scancode, a press when PRESSED is 1.
key() {
    echo $((0x01000000 | $2 << 16 | $1))
}

F1=58
LCTRL=224
LALT=226

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# view STEP: the lines and the cursor of step STEP's console_read, as one JSON value.
view() {
    jq -c -s "map(select(.id == 1000 + $1))[0].result.structuredContent" "$out"
}

start rescue
keys 'he'
clocks "$KEY_CLOCKS"
screen
push "$(key "$LCTRL" 1)"
push "$(key "$LALT" 1)"
push "$(key "$F1" 1)"
clocks "$KEY_CLOCKS"
screen
push "$(key "$F1" 0)"
push "$(key "$LALT" 0)"
push "$(key "$LCTRL" 0)"
cmd 'lp'
finish

expect 1 '/> he' 'all(.[]; . == "")'
[ "$(view 1)" = "$(view 2)" ] || fail "the rescue key changed the screen: $(view 1) then $(view 2)"
expect 3 '/> help' '.[0] == "Commands:" and all(.[]; test("unknown") | not)'

start calls
cmd 'run /BIN/TST/VCON' "$VCON_CLOCKS"
keys 'z'
clocks "$STEP_CLOCKS"
screen
push "$(key "$LCTRL" 1)"
push "$(key "$LALT" 1)"
push "$(key "$F1" 1)"
push "$(key "$F1" 0)"
push "$(key "$LALT" 0)"
push "$(key "$LCTRL" 0)"
clocks "$KEY_CLOCKS"
screen
keys 'k'
clocks "$STEP_CLOCKS"
screen
finish

# Step 1, before z: SHELL's screen, without the listing. Step 2: console A, shown, with it.
expect 1 '/> run /BIN/TST/VCON' 'all(.[]; . != "SHELL")'
expect 2 'MORE' 'true'
expect 2 'SHELL' 'all(.[]; startswith("VCON") | not)'
expect_lines 3 '/> run /BIN/TST/VCON' '' \
    'VCON errors 12' \
    'VCON A 2 size 4800 listing 1 changed 1' \
    'VCON B 3 push 0 more 0' \
    'VCON pointer -3 0 02001405' \
    'VCON scroll 34_ 1e 1e' \
    'VCON stranger -1 -1 -1 -1 -1' \
    'VCON free 0 blocked 1 again 0' \
    'VCON moved z'
expect_lines 4 'VCON moved z' '/>' 'VCON shown 0 same 1' 'exit 0'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
