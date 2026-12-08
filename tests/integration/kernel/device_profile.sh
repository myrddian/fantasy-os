#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
probe=$5
libc=$6
gfx=$7
snd=$8
lisp=$9

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"profile-device-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000
. "$(dirname "$0")/session.sh"

installed() {
    "$disk_tool" "$system_img" get "$1" "$scratch/installed"
    cmp "$2" "$scratch/installed"
}

installed /SYS/LIB/LIBC.O "$libc"
installed /SYS/LIB/LIBGFX.O "$gfx"
installed /SYS/LIB/LIBSND.O "$snd"
installed /BIN/LISP "$lisp"

image=$scratch/profile.img
cp "$system_img" "$image"
"$disk_tool" "$image" put "$probe" /BIN/AVPROBE
start profile
keys 'run AVPROBE\n'
clocks 50000000
clocks 50000000
clocks 50000000
screen
finish "$image"
expect_lines 1 '/> run AVPROBE' '/>' 'profile devices and precise waits passed' 'exit 0'
echo "Packaged devices, transfers, task-local refusals and precise waits passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
