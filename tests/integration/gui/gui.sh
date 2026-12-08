# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Sourced by the GUI tests: MCP sessions on build/gui.img, whose /SYS/BOOT.CFG runs /BIN/GUI
# (docs/superpowers/plans G2). It builds on tests/integration/kernel/session.sh, whose start,
# clocks, call and finish queue and send the requests. The caller sets mcp, kernel, disk_tool,
# gui_img, scratch and INIT, and sources this file. A caller outside tests/integration/gui, such
# as tests/gui/bench.sh, sets gui_tests to that directory first.

# Boot, the mount, loading /BIN/GUI with LIBGFX, its first frames and the rescue SHELL on
# console 2.
BOOT_CLOCKS=${BOOT_CLOCKS:-150000000}
STEP_CLOCKS=${STEP_CLOCKS:-10000000}

# shellcheck source=tests/integration/kernel/session.sh
. "${gui_tests:-$(dirname "$0")}/../kernel/session.sh"

# gui_disk NAME THEME [BENCH]: a copy of gui.img at $scratch/NAME.img whose BOOT.CFG names THEME,
# and with BENCH a BENCH= line too (system/gui/bench.HC), which can size the MAIN pane.
gui_disk() {
    cp "$gui_img" "$scratch/$1.img"
    printf 'SESSION=/BIN/GUI\nUSER=USER\nTHEME=%s\n' "$2" >"$scratch/$1.cfg"
    if [ -n "${3:-}" ]; then
        printf 'BENCH=%s\n' "$3" >>"$scratch/$1.cfg"
    fi
    "$disk_tool" "$scratch/$1.img" write "$scratch/$1.cfg" /SYS/BOOT.CFG >/dev/null ||
        fail "cannot write BOOT.CFG into $1.img"
}

# result N: tool call 2000 + N's structured content.
result() {
    jq -c -s "map(select(.id == 2000 + $1))[0].result.structuredContent" "$out"
}

# has_line N TEXT: call N, a console_cells, holds a line equal to TEXT.
has_line() {
    result "$1" | jq -e --arg line "$2" '.lines | index($line) != null' >/dev/null ||
        fail "no line '$2' in: $(result "$1")"
}

# pixels N SIZE: call N's frame_read rows, split into pixels of SIZE hex digits, one a line.
pixels() {
    result "$1" | jq -r --argjson n "$2" '.rows[] | . as $row | range(0; length; $n) | $row[.:. + $n]'
}

# only N SIZE VALUE...: every pixel of call N's frame_read is one of VALUE.
only() {
    n=$1
    size=$2
    shift 2
    for pixel in $(pixels "$n" "$size" | sort -u); do
        printf '%s\n' "$@" | grep -qx "$pixel" || fail "frame_read $n shows $pixel, not only $*"
    done
}

# shows N SIZE VALUE...: each VALUE is a pixel of call N's frame_read.
shows() {
    n=$1
    size=$2
    shift 2
    for value in "$@"; do
        pixels "$n" "$size" | grep -qx "$value" || fail "frame_read $n never shows $value"
    done
}

# chrome_reads: queues frame_read calls over the chrome, raster then composed, for the frame bar
# (rows 0 to 15) and the three bottom lines (rows 720 to 767), the first 64 columns each, then the
# desktop's raster at (480, 360).
chrome_reads() {
    call frame_read '{"x":0,"y":0,"w":64,"h":16,"layer":"raster"}'
    call frame_read '{"x":0,"y":0,"w":64,"h":16}'
    call frame_read '{"x":0,"y":720,"w":64,"h":48,"layer":"raster"}'
    call frame_read '{"x":0,"y":720,"w":64,"h":48}'
    call frame_read '{"x":480,"y":360,"w":8,"h":8,"layer":"raster"}'
}

# free_kib IMAGE: the free 512-byte data clusters of a FAT v3 image (spec/disk/fat-v3.md), in KiB
# as DiskFree() * 512 / 1024: table entries that are 0, from the data start to the last cluster.
free_kib() {
    python3 -I -c '
import struct, sys
data = open(sys.argv[1], "rb").read()
total, start, data_start = struct.unpack_from("<I", data, 8)[0], 512, struct.unpack_from("<I", data, 28)[0]
last = min(total - 1, 0xFFFD)
free = sum(1 for n in range(data_start, last + 1) if struct.unpack_from("<H", data, start + 2 * n)[0] == 0)
print(free * 512 // 1024)
' "$1"
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
