#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx-v2.sh MCP KERNEL DISK-TOOL SYSTEM-IMG INTERIM PANE
# LIBGFX v3 on a Graphics V2 machine with the oracle sizes (ruling L4). INTERIM is
# tests/integration/kernel/libgfx-v2/interim.c and PANE is the pane suite's program.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
interim=$5
pane=$6

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libgfx-v2-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000

# cons32-mcp on the V2 machine, for the suites that take an MCP binary and know no options.
case $mcp in
    /*) real_mcp=$mcp ;;
    *) real_mcp=$PWD/$mcp ;;
esac
cat >"$scratch/mcp-v2" <<WRAPPER
#!/bin/sh
exec "$real_mcp" "\$@" --graphics v2 --tram-input-kib 512 --tram-map-kib 64
WRAPPER
chmod +x "$scratch/mcp-v2"
mcp=$scratch/mcp-v2

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# open_v2_interim (ruling L12): the open is refused, the task runs on, and the device was never
# committed to and is still stopped.
cp "$system_img" "$scratch/v2.img"
"$disk_tool" "$scratch/v2.img" put "$interim" /BIN/TST/GFXV2
start interim
cmd 'run /BIN/TST/GFXV2'
call video_inspect
finish "$scratch/v2.img"
expect_lines 1 '/> run /BIN/TST/GFXV2' '/>' 'LIBGFX V2 interim open refused' 'exit 0'
jq -e -s 'map(select(.id == 2001))[0].result.structuredContent |
    .device == 2 and .v2.commit_seq == 0 and .v2.control == 1' "$out" >/dev/null ||
    fail "video state after the refused open: $(jq -s -c 'map(select(.id == 2001))[0].result.structuredContent.v2' "$out")"
echo "libgfx v2: the interim open refusal passed"

# pane_binds_nothing: the pane suite, unedited, on the V2 machine.
sh "$(dirname "$0")/libgfx_pane.sh" "$mcp" "$kernel" "$disk_tool" "$system_img" "$pane"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
