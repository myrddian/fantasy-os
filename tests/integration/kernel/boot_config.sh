#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: boot_config.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# Session boot (spec/abi/kernel-v1.md#session): KernelMain runs the program that /SYS/BOOT.CFG names
# and falls back to /BIN/SHELL, with one line saying why, when the file or the program is
# missing or the program keeps ending at once.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"boot-config-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000
ECHO_CLOCKS=30000000
GREETING='CONS-32 shell. Type help for the commands.'
WORKSPACE='boot: guest workspace interface ready'
LAUNCH_SHELL='boot: launching /BIN/SHELL'

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# image NAME TEXT: a copy of the system disk whose /SYS/BOOT.CFG holds TEXT (printf format), or
# has none when TEXT is "-".
image() {
    cp "$system_img" "$scratch/$1.img"
    "$disk_tool" "$scratch/$1.img" rm /SYS/BOOT.CFG
    if [ "$2" != "-" ]; then
        # shellcheck disable=SC2059
        printf "$2" >"$scratch/$1.cfg"
        "$disk_tool" "$scratch/$1.img" put "$scratch/$1.cfg" /SYS/BOOT.CFG
    fi
}

# The system disk names the shell, and boots as it always did.
"$disk_tool" "$system_img" get /SYS/BOOT.CFG "$scratch/system.cfg"
[ "$(cat "$scratch/system.cfg")" = "SESSION=/BIN/SHELL" ] ||
    fail "the system disk's /SYS/BOOT.CFG does not name /BIN/SHELL"
start shell
screen
finish
expect_lines 1 'boot: starting session' '/>' "$WORKSPACE" "$LAUNCH_SHELL" "$GREETING"

# A session that ends at once is run five times, with the backoff, and then the shell runs.
image hello 'SESSION=/BIN/TST/HELLO\n'
start hello
clocks "$BOOT_CLOCKS"
clocks "$BOOT_CLOCKS"
screen
cmd 'help'
finish "$scratch/hello.img"
hello='HELLO from HolyC32'
expect_lines 1 'boot: launching /BIN/TST/HELLO' '/>' "$hello" "$hello" "$hello" "$hello" "$hello" \
    "session: /BIN/TST/HELLO quit within a second 5 times; running /BIN/SHELL" "$GREETING"
expect 2 '/> help' '.[0] == "Commands:"'

# Without /SYS/BOOT.CFG the shell runs.
image missing -
start missing
screen
finish "$scratch/missing.img"
expect_lines 1 'boot: starting session' '/>' "session: no /SYS/BOOT.CFG; running /BIN/SHELL" \
    "$WORKSPACE" "$LAUNCH_SHELL" "$GREETING"

# A session that is not on the disk.
image nope 'SESSION=/BIN/NOPE\n'
start nope
screen
finish "$scratch/nope.img"
expect_lines 1 'boot: launching /BIN/NOPE' '/>' "session: no /BIN/NOPE; running /BIN/SHELL" "$GREETING"

# A session that is no program, and one that keeps finding no space (HUGE's heap request does not
# fit the pool), which is tried five times, a second apart, before the shell runs.
image readme 'SESSION=/README.TXT\n'
start readme
screen
finish "$scratch/readme.img"
expect_lines 1 'boot: launching /README.TXT' '/>' "session: /README.TXT did not start, error -9; running /BIN/SHELL" \
    "$GREETING"
image huge 'SESSION=/BIN/TST/HUGE\n'
start huge
clocks "$BOOT_CLOCKS"
clocks "$BOOT_CLOCKS"
screen
finish "$scratch/huge.img"
expect_lines 1 'boot: launching /BIN/TST/HUGE' '/>' "session: /BIN/TST/HUGE did not start, error -3; running /BIN/SHELL" \
    "$GREETING"

# A last line with no newline names the session.
image last 'OTHER=1\nSESSION=/BIN/NOPE'
start last
screen
finish "$scratch/last.img"
expect_lines 1 'boot: launching /BIN/NOPE' '/>' "session: no /BIN/NOPE; running /BIN/SHELL" "$GREETING"

# A path of 256 bytes is too long and names no session.
image long "SESSION=/$(printf '%255s' '' | tr ' ' A)\n"
start long
screen
finish "$scratch/long.img"
expect_lines 1 'boot: starting session' '/>' "session: /SYS/BOOT.CFG names no session; running /BIN/SHELL" \
    "$WORKSPACE" "$LAUNCH_SHELL" "$GREETING"

# A file without a SESSION line, and one whose SESSION is empty.
image none '# no session here\nSHELL=/BIN/SHELL\n'
start none
screen
finish "$scratch/none.img"
expect_lines 1 'boot: starting session' '/>' "session: /SYS/BOOT.CFG names no session; running /BIN/SHELL" \
    "$WORKSPACE" "$LAUNCH_SHELL" "$GREETING"
image empty 'SESSION=\n'
start empty
screen
finish "$scratch/empty.img"
expect_lines 1 'boot: starting session' '/>' "session: /SYS/BOOT.CFG names no session; running /BIN/SHELL" \
    "$WORKSPACE" "$LAUNCH_SHELL" "$GREETING"

# CRLF lines and other lines around SESSION. The session is the home task and gets the input.
image echo '# the session\r\nSESSION=/BIN/TST/ECHO  \r\nOTHER=1\r\n'
start echo
keys 'hi\n'
clocks "$ECHO_CLOCKS"
screen
finish "$scratch/echo.img"
expect_lines 1 'boot: launching /BIN/TST/ECHO' '' "ECHO got 2: hi"

echo "boot config: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
