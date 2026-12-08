#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: snd_sample_clip.sh MCP KERNEL CC LD DISK-TOOL SYSTEM-IMG LIBC LIBSND
set -eu

mcp=$1
kernel=$2
cc=$3
ld=$4
disk_tool=$5
system_img=$6
libc=$7
libsnd=$8
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"libsnd-sample-clip","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=50000000
STEP_CLOCKS=30000000
. "$here/session.sh"

"$cc" --isa=6 -I kernel/include -o "$scratch/client.o" "$here/snd-sample-clip/client.c"
"$ld" --libc "$libc" -o "$scratch/SNDPCM" "$scratch/client.o" "$libsnd"
cp "$system_img" "$scratch/clip.img"
"$disk_tool" "$scratch/clip.img" put "$scratch/SNDPCM" /BIN/SNDPCM
start clip
cmd 'run sndpcm'
cmd 'run sndpcm cpu'
finish "$scratch/clip.img"

for run in 1 2; do
    command='run sndpcm'
    if [ "$run" -eq 2 ]; then
        command='run sndpcm cpu'
    fi
    expect "$run" "/> $command" 'any(.[]; . == "exit 85") and
        any(.[]; . == "snd-sample-clip lifecycle passed")'
done
echo 'snd-sample-clip: validation, pinning, retrigger, stealing, refusal and suffix recovery passed'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
