#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: gfx_seq.sh MCP KERNEL CC LD DISK-TOOL SYSTEM-IMG LIBC LIBGFX [trial]
set -eu

mcp=$1
kernel=$2
cc=$3
ld=$4
disk_tool=$5
system_img=$6
libc=$7
libgfx=$8
mode=${9:-cpu}
case "$mode" in
    cpu) want='any(.[]; . == "gfx-seq CPU backend")' ;;
    trial) want='any(.[]; . == "gfx-seq guarded backend" or . == "gfx-seq older backend")' ;;
    *) exit 2 ;;
esac
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libgfx-seq","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000
. "$here/session.sh"

"$cc" -I kernel/include -o "$scratch/client.o" "$here/gfx-seq/client.c"
"$ld" --libc "$libc" -o "$scratch/GFXSEQ" "$scratch/client.o" "$libgfx"
cp "$system_img" "$scratch/gfx.img"
"$disk_tool" "$scratch/gfx.img" put "$scratch/GFXSEQ" /BIN/GFXSEQ

start gfxseq
cmd "run gfxseq $mode"
finish "$scratch/gfx.img"
expect 1 "/> run gfxseq $mode" "any(.[]; . == \"exit 84\") and $want"
jq -r -s 'map(select(.id == 1001))[0].result.structuredContent.lines[] |
    select(startswith("gfx-seq ") or . == "exit 84")' "$out"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
