#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# The rectangle operations from every toolchain: cons32_block.h in C and HolyC32 on the host and
# with the actual CC and LD on the kernel, the asm mnemonics, the -S writer, the disassembler,
# the kernel's ELF loader, and /BIN/TST/BLOCKRECT, the brief's 64 x 48 keyed sprite.
set -eu

mcp=$1
kernel=$2
cc=$3
ld=$4
disk_tool=$5
system_img=$6
libc=$7
native=$8
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"block-rect","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000
. "$here/session.sh"

build_command() {
    keys "$1\\n"
    chunks=$2
    while [ "$chunks" -gt 0 ]; do
        clocks 50000000
        chunks=$((chunks - 1))
    done
    screen
}

fixture=tests/integration/kernel/block-access/rect_hc.HC
"$cc" --isa=6 -I system/include -o "$scratch/rect_hc.o" "$fixture"
"$ld" --libc "$libc" -o "$scratch/RECTHC" "$scratch/rect_hc.o"
"$cc" --compile-all --isa=6 -S -I system/include -o "$scratch/rect.s32" "$fixture"
"$cc" --compile-all --isa=6 -I system/include -o "$scratch/rect.c32n" "$fixture"
"$native" asm "$scratch/rect.s32" | cmp - "$scratch/rect.c32n"
"$native" disasm "$scratch/rect.c32n" >"$scratch/disassembled.s32"
for name in MOVER FILLR MOVEK; do
    grep -E "^    $name$" "$scratch/rect.s32" >/dev/null || fail "-S output lacks $name"
    grep -E "^$name ; " "$scratch/disassembled.s32" >/dev/null || fail "disassembly lacks $name"
done
printf '%s\n' '#include <cons32_block.h>' 'int main(void) { return __builtin_mover(0, 0); }' \
    >"$scratch/arity.c"
if "$cc" --isa=6 --check -I system/include "$scratch/arity.c" 2>"$scratch/arity-diag"; then
    fail "builtin accepted extra operands"
fi
grep -F "'__builtin_mover' takes 1 argument" "$scratch/arity-diag" >/dev/null

cp "$system_img" "$scratch/rect.img"
"$disk_tool" "$scratch/rect.img" mkdir /RECT
"$disk_tool" "$scratch/rect.img" put "$fixture" /RECT/rect_hc.HC

start rect
cmd 'cd /RECT'
build_command 'run CC --isa=6 -c rect_hc.HC' 5
build_command 'run LD -o RECTHC rect_hc.o' 2
cmd 'run ./RECTHC' 30000000
cmd 'run /BIN/TST/BLOCKRECT' 50000000
clocks 50000000
clocks 50000000
screen
finish "$scratch/rect.img" "$scratch/rect-out.img"

expect_lines 2 '/RECT> run CC --isa=6 -c rect_hc.HC' '/RECT>' 'exit 0'
expect_lines 3 '/RECT> run LD -o RECTHC rect_hc.o' '/RECT>' 'exit 0'
expect_lines 4 '/RECT> run ./RECTHC' '/RECT>' 'exit 87'
expect_lines 6 '/RECT> run /BIN/TST/BLOCKRECT' '/RECT>' 'block rect passed' 'exit 86'
for name in rect_hc.o RECTHC; do
    "$disk_tool" "$scratch/rect-out.img" get "/RECT/$name" "$scratch/guest-$name"
    cmp "$scratch/$name" "$scratch/guest-$name" || fail "guest and host differ for $name"
done

echo 'block rect: cons32_block.h in C and HolyC32, guest CC and LD parity, mnemonics and sprite passed'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
