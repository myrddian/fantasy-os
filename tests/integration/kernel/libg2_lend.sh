#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libg2_lend.sh MCP KERNEL DISK-TOOL SYSTEM-V2-IMG EPOCH
# LIBG2 on kernel ABI v9 (spec/abi/libg2-v1.md#holds-and-the-epoch): EPOCH, the probe
# tests/integration/kernel/libg2/epoch.c, lends its screen to a copy of itself whose g2_open
# borrows and publishes, sees CONFLICT while lent and LOST after, and restores.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
epoch=$5

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libg2-lend-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000
GRAPHICS_ARGS='--graphics v2 --tram-input-kib 512 --tram-map-kib 64'

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

cp "$system_img" "$scratch/v2.img"
"$disk_tool" "$scratch/v2.img" put "$epoch" /BIN/TST/G2EPOCH
start lend
cmd 'run /BIN/TST/G2EPOCH' 400000000
finish "$scratch/v2.img"
expect_lines 1 '/> run /BIN/TST/G2EPOCH' '/>' 'LIBG2 epoch checks passed' 'exit 0'
echo "libg2 lend: the borrow's g2_open, CONFLICT, LOST and g2_restore passed"
