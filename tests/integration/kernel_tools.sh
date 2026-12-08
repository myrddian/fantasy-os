#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: kernel_tools.sh MCP MONITOR CC KERNEL.c32n EXPORTS.c DISK-TOOL SYSTEM-IMG LD KERNEL.o OTHER.o
# The real kernel in cons32-mcp with the system disk, as run by make test-kernel-tools:
# kernel/console_api.sh checks programs' console calls, kernel/debug.sh runs the kernel-aware MCP
# tools (crash_report, task_list and symbol_lookup) end to end, kernel/symbols.sh checks the kernel
# object's symbols in the MCP tools and that OTHER.o, another kernel's object, places none, and
# kernel/palette.sh checks the console colours, kernel/sampled_profile.sh that a sampled profile names
# kernel functions, and kernel/boot_stage.sh checks where the boot stage
# places the kernel object, KERNEL.o, and that it refuses one with a foreign import.
set -eu

mcp=$1
monitor=$2
cc=$3
kernel=$4
exports=$5
disk_tool=$6
system_img=$7
ld=$8
kernel_object=$9
other_object=${10}
here=$(dirname "$0")

# Programs' input events and console calls.
sh "$here/kernel/console_api.sh" "$mcp" "$kernel" "$system_img"

# The text palette the kernel loads at boot.
sh "$here/kernel/palette.sh" "$monitor" "$kernel" "$system_img"

# The kernel-aware MCP tools on the real kernel and the system disk.
sh "$here/kernel/debug.sh" "$mcp" "$kernel" "$exports" "$disk_tool" "$system_img"

# The kernel object's symbols in the MCP tools (--symbols).
sh "$here/kernel/symbols.sh" "$mcp" "$kernel" "$kernel_object" "$system_img" "$other_object"

# The sampled profile names the kernel's hot functions.
sh "$here/kernel/sampled_profile.sh" "$mcp" "$kernel" "$kernel_object" "$system_img"

# The boot stage on 16, 32 and 64 MiB, and its refusal of a foreign import.
sh "$here/kernel/boot_stage.sh" "$mcp" "$monitor" "$cc" "$ld" "$kernel" "$kernel_object" "$exports" \
    "$system_img"

echo "kernel_tools: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
