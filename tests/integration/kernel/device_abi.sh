#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: device_abi.sh MCP KERNEL.c32n CC LD DISK-TOOL SYSTEM-IMG LIBC
# Compile the same library and its C and HolyC32 callers on the host and in the guest.
set -eu

mcp=$1
kernel=$2
cc=$(cd "$(dirname "$3")" && pwd)/$(basename "$3")
ld=$(cd "$(dirname "$4")" && pwd)/$(basename "$4")
disk_tool=$5
system_img=$6
libc=$(cd "$(dirname "$7")" && pwd)/$(basename "$7")
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"device-abi-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000

# shellcheck source=tests/integration/kernel/session.sh
. "$here/session.sh"

# Keep a command below the input FIFO limit and leave time for CC or LD to finish.
build_command() {
    printf '%s\n' "$1" | fold -w 24 >"$scratch/command"
    while IFS= read -r piece; do
        keys "$piece"
        clocks "$STEP_CLOCKS"
    done <"$scratch/command"
    keys '\n'
    clocks 50000000
    clocks 50000000
    screen
}

mkdir "$scratch/host"
cp "$here/device-abi/"* "$scratch/host/"
(
    cd "$scratch/host"
    "$cc" -c probe.c
    "$cc" -c range.c
    "$cc" -c client.c
    "$cc" -c client_hc.HC
    "$ld" --library --export abi_probe -o DEVICE.O probe.o range.o
    "$ld" --libc "$libc" -o CPROBE client.o DEVICE.O
    "$ld" --libc "$libc" -o HCPROBE client_hc.o DEVICE.O
)

cp "$system_img" "$scratch/device.img"
"$disk_tool" "$scratch/device.img" mkdir /ABI
for source in "$here/device-abi/"*; do
    "$disk_tool" "$scratch/device.img" put "$source" "/ABI/$(basename "$source")"
done

start abi
cmd 'cd /ABI'
build_command 'run CC -c probe.c'
build_command 'run CC -c range.c'
build_command 'run CC -c client.c'
build_command 'run CC -c client_hc.HC'
build_command 'run LD --library --export abi_probe -o DEVICE.O probe.o range.o'
build_command 'run LD -o CPROBE client.o DEVICE.O'
build_command 'run LD -o HCPROBE client_hc.o DEVICE.O'
cmd 'run ./CPROBE'
cmd 'run ./HCPROBE'
finish "$scratch/device.img" "$scratch/device-out.img"

expect_lines 1 '/> cd /ABI' '/ABI>'
expect_lines 2 '/ABI> run CC -c probe.c' '/ABI>' "exit 0"
expect_lines 3 '/ABI> run CC -c range.c' '/ABI>' "exit 0"
expect_lines 4 '/ABI> run CC -c client.c' '/ABI>' "exit 0"
expect_lines 5 '/ABI> run CC -c client_hc.HC' '/ABI>' "exit 0"
expect_lines 6 '/ABI> run LD --library --export abi_probe -o DEVICE.O probe.o range.o' '/ABI>' "exit 0"
expect_lines 7 '/ABI> run LD -o CPROBE client.o DEVICE.O' '/ABI>' "exit 0"
expect_lines 8 '/ABI> run LD -o HCPROBE client_hc.o DEVICE.O' '/ABI>' "exit 0"
expect_lines 9 '/ABI> run ./CPROBE' '/ABI>' "exit 41"
expect_lines 10 '/ABI> run ./HCPROBE' '/ABI>' "exit 42"

for name in probe.o range.o client.o client_hc.o DEVICE.O CPROBE HCPROBE; do
    "$disk_tool" "$scratch/device-out.img" get "/ABI/$name" "$scratch/$name"
    cmp "$scratch/$name" "$scratch/host/$name" || fail "guest /ABI/$name differs from the host build"
done

echo "device_abi: guest and host ELF parity, C and HolyC32 calls, and guarded outputs passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
