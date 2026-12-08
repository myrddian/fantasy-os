#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: libgfx_pane.sh MCP KERNEL DISK-TOOL SYSTEM-IMG PROGRAM
# The LIBGFX pane backend (spec/abi/libgfx-v2.md) on the guest kernel. /BIN/TST/PANE
# (tests/integration/graphics/pane.c), run from SHELL, draws on a 64 x 32 pixel console from a
# thread on it, checks the surface bytes and the refused calls, and prints the damage each
# present reported.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
program=$5

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"pane-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=60000000
STEP_CLOCKS=50000000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

cp "$system_img" "$scratch/pane.img"
"$disk_tool" "$scratch/pane.img" put "$program" /BIN/TST/PANE

start pane
cmd 'run /BIN/TST/PANE'
finish "$scratch/pane.img"

expect_lines 1 '/> run /BIN/TST/PANE' '/>' \
    'PANE damage 1 fence 1: 1 0 0 64 32' \
    'PANE damage 2 fence 2: 1 10 8 54 24' \
    'PANE damage 3 fence 3: 1 0 0 64 30' \
    'PANE checks passed' \
    'exit 0'
echo "libgfx pane: the pane backend on a pixel console passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
