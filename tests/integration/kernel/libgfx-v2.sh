#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx-v2.sh MCP KERNEL DISK-TOOL SYSTEM-IMG SESSION CORE PANE LIBRARY PROBE
# LIBGFX v3 on a Graphics V2 machine with the oracle sizes (ruling L4). SESSION is the probe of
# the V2 driver's sessions (tests/integration/kernel/libgfx-v2/session.c), CORE the probe of its
# core (core.c), PANE the pane suite's program, and LIBRARY and PROBE what libgfx.sh takes.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
session=$5
core=$6
pane=$7
library=$8
probe=$9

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

# The session probe runs first on its machine: open_close_v2 counts the device's frames from 0.
# It ends, so the kernel's release leaves the device stopped and idle.
# The window surface of session_batch, columns 100 to 299 of rows 80 to 199: its top left corner
# from the row above, its top right corner, and its bottom left corner to the row below.
WINDOW_TOP='{"x":96,"y":79,"w":64,"h":2,"layer":"raster"}'
WINDOW_RIGHT='{"x":268,"y":79,"w":64,"h":2,"layer":"raster"}'
WINDOW_BOTTOM='{"x":96,"y":199,"w":64,"h":2,"layer":"raster"}'
FIRST_ROW='{"x":0,"y":0,"w":64,"h":1,"layer":"raster"}'
repeat() {
    awk -v text="$1" -v count="$2" 'BEGIN { for (i = 0; i < count; i++) printf "%s", text }'
}
cp "$system_img" "$scratch/v2.img"
"$disk_tool" "$scratch/v2.img" put "$session" /BIN/TST/GFXV2
start session
keys 'run /BIN/TST/GFXV2\n'
clocks 200000000
call frame_read "$WINDOW_TOP"
call frame_read "$WINDOW_RIGHT"
call frame_read "$WINDOW_BOTTOM"
call mailbox_send '{"word":1196949505}'
clocks 40000000
call frame_read "$FIRST_ROW"
call mailbox_send '{"word":1196949506}'
clocks 20000000
call frame_read "$FIRST_ROW"
call mailbox_send '{"word":1196949507}'
clocks 30000000
# The stepped lines of session_line: about 33,000 stepper steps a walk, with interrupts off.
clocks 200000000
# session_queue: four queues of up to 256 entries and the frames they wait for.
clocks 60000000
screen
call video_inspect
finish "$scratch/v2.img"
expect_lines 1 '/> run /BIN/TST/GFXV2' '/>' 'LIBGFX V2 session checks passed' 'exit 0'
window_rows() {
    jq -r -s --argjson id "$1" 'map(select(.id == $id))[0].result.structuredContent.rows | join(" ")' "$out"
}
[ "$(window_rows 2001)" = "$(repeat 01 64) $(repeat 01 4)$(repeat 09 60)" ] ||
    fail "session checkpoint 1, the window's top left corner: $(window_rows 2001)"
[ "$(window_rows 2002)" = "$(repeat 01 64) $(repeat 09 32)$(repeat 01 32)" ] ||
    fail "session checkpoint 1, the window's top right corner: $(window_rows 2002)"
[ "$(window_rows 2003)" = "$(repeat 01 4)$(repeat 09 60) $(repeat 01 64)" ] ||
    fail "session checkpoint 1, the window's bottom left corner: $(window_rows 2003)"
[ "$(window_rows 2005)" = "$(repeat 03 8)$(repeat 09 8)$(repeat 03 48)" ] ||
    fail "session checkpoint 2, a direct session's first frame: $(window_rows 2005)"
[ "$(window_rows 2007)" = "$(repeat 03 8)$(repeat 09 8)$(repeat 03 8)$(repeat 0a 8)$(repeat 03 32)" ] ||
    fail "session checkpoint 3, a direct session's second frame: $(window_rows 2007)"
jq -e -s 'map(select(.id == 2009))[0].result.structuredContent |
    .device == 2 and .v2.control == 1 and .v2.frame_state == 0 and .v2.commit_refusals == 0' \
    "$out" >/dev/null ||
    fail "video state after the session probe: $(jq -s -c 'map(select(.id == 2009))[0].result.structuredContent.v2' "$out")"
echo "libgfx v2: sessions, the batch, the window surface, the calls and the shared code passed"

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
clocks 200000000
call frame_read "$ROW"
call mailbox_send '{"word":1196949505}'
clocks 20000000
call frame_read "$ROW"
call mailbox_send '{"word":1196949506}'
clocks 60000000
screen
call video_inspect
finish "$scratch/core.img"
expect_lines 1 '/> run /BIN/TST/GFXCORE' '/>' 'LIBGFX V2 core checks passed' 'exit 0'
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
# The V1 suite's probes for the calls the V2 driver has. A later task adds its probe's name here
# when it ports the calls (ruling L5 guards the V1 pixel and register reads inside each probe).
LIBGFX_PROBES='sessions fills lines blits text' sh "$(dirname "$0")/libgfx.sh" "$mcp" "$kernel" "$disk_tool" \
    "$system_img" "$library" "$probe"

sh "$(dirname "$0")/libgfx_pane.sh" "$mcp" "$kernel" "$disk_tool" "$system_img" "$pane"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
