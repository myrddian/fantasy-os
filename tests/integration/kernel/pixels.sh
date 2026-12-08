#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: pixels.sh MCP KERNEL.c32n SYSTEM-IMG
# Pixel consoles, damage and PaletteSet (spec/abi/kernel-v6.md#pixel-consoles) on the real kernel
# through MCP. /BIN/TST/PIXELS (tests/kernel/programs/pixels.c), run from SHELL, checks the calls
# and prints a line for each step. While it waits for a key, console_list shows its console as a
# pixel console. After the key, it frees that console while a thread draws on its surface.
set -eu

mcp=$1
kernel=$2
system_img=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"pixels-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=60000000   # boot, the mount, the session and loading /BIN/SHELL
STEP_CLOCKS=5000000    # one command
PIXELS_CLOCKS=30000000 # PIXELS up to its wait for a key
ORPHAN_CLOCKS=30000000 # the drawer's run past ConFree, and the end

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# result N: tool call 2000 + N's structured content.
result() {
    jq -c -s "map(select(.id == 2000 + $1))[0].result.structuredContent" "$out"
}

start pixels
cmd 'run /BIN/TST/PIXELS' "$PIXELS_CLOCKS"
call console_list
keys 'z'
clocks "$ORPHAN_CLOCKS"
screen
finish

result 1 | jq -e '
    (.consoles | map(.id)) == [1, 2] and
    (.consoles[1] | .kind == "pixel" and .w == 80 and .h == 30 and .owner > 1 and (.shown | not) and
        .surface_w == 256 and .surface_h == 192) and
    (.consoles[0] | .surface_w == 0 and .surface_h == 0)
' >/dev/null || fail "console_list: $(result 1)"
expect_lines 2 '/> run /BIN/TST/PIXELS' '/>' \
    'PIXELS create 2 errors 3 surface 0 256x192 zero 1 resize -4' \
    'PIXELS child 0 stranger -1 text -4' \
    'PIXELS damage 1 10 0 14 15 again 0 changed 1' \
    'PIXELS palette 0 theme -1 range -4' \
    'PIXELS orphan free 0 grid 2 apart 1 drawing 1 back 1' \
    'exit 0'
echo "pixels: pixel consoles, damage and PaletteSet passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
