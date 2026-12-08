#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: kernel_slow.sh MCP MONITOR CC KERNEL.c32n LD DISK-TOOL SYSTEM-IMG EXPORTS.c LIBC
# The kernel scripts that keep make test over its 60 second budget, run by make test-slow: together
# they take over 60 seconds. kernel/shell.sh drives the shell on the real kernel with the system
# disk, and kernel/boot_config.sh checks session boot from /SYS/BOOT.CFG.
# kernel/pool.sh loads a 5 MiB program file and runs CC and LD at once. kernel/cc_ld.sh compiles,
# links and runs a program with /BIN/CC and /BIN/LD.
set -eu

mcp=$1
monitor=$2
cc=$3
kernel=$4
ld=$5
disk_tool=$6
system_img=$7
exports=$8
libc=$9
here=$(dirname "$0")

# The shell on the real kernel and the system disk.
sh "$here/kernel/shell.sh" "$mcp" "$kernel" "$exports" "$disk_tool" "$system_img"

# Session boot from /SYS/BOOT.CFG.
sh "$here/kernel/boot_config.sh" "$mcp" "$kernel" "$disk_tool" "$system_img"

# The page pool: a 5 MiB program file, and CC and LD at once on 16 MiB.
sh "$here/kernel/pool.sh" "$mcp" "$kernel" "$disk_tool" "$system_img"

# The compiler and ld on CONS-32, against the host's cons32cc and cons32-ld.
sh "$here/kernel/cc_ld.sh" "$mcp" "$monitor" "$kernel" "$cc" "$ld" "$disk_tool" "$system_img" "$libc"

echo "kernel_slow: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
