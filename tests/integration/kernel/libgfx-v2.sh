#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx-v2.sh MCP KERNEL DISK-TOOL SYSTEM-IMG INTERIM CORE PANE
# LIBGFX v3 on a Graphics V2 machine with the oracle sizes (ruling L4). INTERIM is
# tests/integration/kernel/libgfx-v2/interim.c, CORE the probe of the V2 driver's core (core.c)
# and PANE the pane suite's program.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
interim=$5
core=$6
pane=$7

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

# core: the working set, the commit span, the fences and the frame calls, below any session. The
# probe waits at two checkpoints (ruling L3) while the displayed raster page is read, and never
# exits. Checkpoint 1 follows an XOR FILL of FF at (16, 0) that was committed once and left for
# 60 vertical blanks; the page also holds commit_once's FILL of 1 at (0, 0). Checkpoint 2 follows
# one frame that ran an owner FILL of 2 at (32, 0) and a scene-part FILL of 3 at (48, 0).
ROW='{"x":0,"y":0,"w":64,"h":1,"layer":"raster"}'
row() {
    jq -r -s --argjson id "$1" 'map(select(.id == $id))[0].result.structuredContent.rows[0]' "$out"
}
eights() {
    printf '%s' "$1" | sed 's/\(..\)/\1\1\1\1\1\1\1\1/g'
}
cp "$system_img" "$scratch/core.img"
"$disk_tool" "$scratch/core.img" put "$core" /BIN/TST/GFXCORE
start core
keys 'run /BIN/TST/GFXCORE\n'
clocks 100000000
call frame_read "$ROW"
call mailbox_send '{"word":1196949505}'
clocks 20000000
call frame_read "$ROW"
call mailbox_send '{"word":1196949506}'
clocks 60000000
screen
call video_inspect
finish "$scratch/core.img"
expect 1 '/> run /BIN/TST/GFXCORE' '.[0] == "LIBGFX V2 core checks passed"'
[ "$(row 2001)" = "$(eights 0100ff0000000000)" ] ||
    fail "core checkpoint 1, the XOR drawn once: $(row 2001)"
[ "$(row 2003)" = "$(eights 0000000002000300)" ] ||
    fail "core checkpoint 2, two parts in one frame: $(row 2003)"
# The probe's last act is a GRAPHICS_RELEASE: the device is stopped, with the one refused commit.
core_state() {
    jq -s -c 'map(select(.id == 2005))[0].result.structuredContent | {device, v2}' "$out"
}
jq -e -s 'map(select(.id == 2005))[0].result.structuredContent |
    .device == 2 and .v2.commit_refusals == 1 and .v2.control == 1 and .v2.frame_state == 0' \
    "$out" >/dev/null || fail "video state after the core probe: $(core_state)"
echo "libgfx v2: the working set, commit span, fences and frame calls passed"

# pane_binds_nothing: the pane suite, unedited, on the V2 machine.
sh "$(dirname "$0")/libgfx_pane.sh" "$mcp" "$kernel" "$disk_tool" "$system_img" "$pane"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
