#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Exercise actual CC, LD and Lisp on the packed kernel and compare linked guest objects with host.
set -eu

mcp=$1
kernel=$2
cc=$3
ld=$4
disk_tool=$5
system_img=$6
libc=$7
lisp=$8
native=$9
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"block-access","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000
. "$here/session.sh"

build_command() {
    printf '%s\n' "$1" | fold -w 24 >"$scratch/command"
    while IFS= read -r piece; do
        keys "$piece"
        clocks "$STEP_CLOCKS"
    done <"$scratch/command"
    keys '\n'
    chunks=${2:-2}
    while [ "$chunks" -gt 0 ]; do
        clocks 50000000
        chunks=$((chunks - 1))
    done
    screen
}

fixtures=tests/integration/kernel/block-access
"$cc" --isa=6 -I kernel/include -o "$scratch/client.o" "$fixtures/client.c"
"$cc" --isa=6 -o "$scratch/peer.o" "$fixtures/peer.c"
"$cc" --isa=6 -o "$scratch/client_hc.o" "$fixtures/client_hc.HC"
"$ld" --libc "$libc" -o "$scratch/CHECK" "$scratch/client.o"
"$ld" --libc "$libc" -o "$scratch/PEER" "$scratch/peer.o"
"$ld" --libc "$libc" -o "$scratch/HCHECK" "$scratch/client_hc.o"
"$cc" --compile-all --isa=6 -S -I kernel/include -o "$scratch/block.s32" "$fixtures/client_hc.HC"
"$cc" --compile-all --isa=6 -I kernel/include -o "$scratch/block.c32n" "$fixtures/client_hc.HC"
"$native" asm "$scratch/block.s32" >"$scratch/block-asm.c32n"
cmp "$scratch/block.c32n" "$scratch/block-asm.c32n"
if "$cc" --isa=5 --check "$fixtures/client_hc.HC" 2>"$scratch/legacy-diag"; then
    fail "compiler accepted a retired native target"
fi
grep -F -- '--isa must be 6' "$scratch/legacy-diag" >/dev/null
printf '%s\n' 'int main(void) { return __builtin_movew(0, 0, 0, 0, 0); }' > "$scratch/arity.c"
if "$cc" --isa=6 --check "$scratch/arity.c" 2>"$scratch/arity-diag"; then
    fail "builtin accepted extra operands"
fi
grep -F "'__builtin_movew' takes 3 arguments" "$scratch/arity-diag" >/dev/null

cp "$system_img" "$scratch/blocks.img"
"$disk_tool" "$scratch/blocks.img" mkdir /BLOCK
for name in peer.c client_hc.HC range.lsp; do
    "$disk_tool" "$scratch/blocks.img" put "$fixtures/$name" "/BLOCK/$name"
done
"$disk_tool" "$scratch/blocks.img" put "$libc" /BLOCK/PROFILE.O
"$disk_tool" "$scratch/blocks.img" put "$scratch/CHECK" /BLOCK/CHECK
"$disk_tool" "$scratch/blocks.img" put "$lisp" /BIN/LISP51

start blocks
cmd 'cd /BLOCK'
build_command 'run CC --isa=6 -c peer.c' 5
build_command 'run CC --isa=6 -c client_hc.HC' 5
build_command 'run LD --libc PROFILE.O -o PEER peer.o'
build_command 'run LD --libc PROFILE.O -o HCHECK client_hc.o'
cmd 'run ./CHECK' 30000000
cmd 'run ./HCHECK' 30000000
cmd 'run ./PEER' 30000000
finish "$scratch/blocks.img" "$scratch/blocks-out.img"

expect_lines 2 '/BLOCK> run CC --isa=6 -c peer.c' '/BLOCK>' 'exit 0'
expect_lines 3 '/BLOCK> run CC --isa=6 -c client_hc.HC' '/BLOCK>' 'exit 0'
expect_lines 4 '/BLOCK> run LD --libc PROFILE.O -o PEER peer.o' '/BLOCK>' 'exit 0'
expect_lines 5 '/BLOCK> run LD --libc PROFILE.O -o HCHECK client_hc.o' '/BLOCK>' 'exit 0'
expect_lines 6 '/BLOCK> run ./CHECK' '/BLOCK>' 'exit 83'
expect_lines 7 '/BLOCK> run ./HCHECK' '/BLOCK>' 'exit 84'
expect_lines 8 '/BLOCK> run ./PEER' '/BLOCK>' 'exit 85'
for name in peer.o client_hc.o PEER HCHECK; do
    "$disk_tool" "$scratch/blocks-out.img" get "/BLOCK/$name" "$scratch/guest-$name"
    cmp "$scratch/$name" "$scratch/guest-$name" || fail "guest and host differ for $name"
done

start lisp
build_command 'run lisp51 --no-debugger --seed' 4
cmd ':load /BLOCK/RANGE.LSP'
cmd '(range-probe)' 50000000
keys '(copy-string-range \"x\" '
clocks "$STEP_CLOCKS"
cmd '2 \"x\" 0 1)'
cmd '(fill-vector-range 4096 0 8 1)'
cmd '(rect-probe)' 50000000
cmd '(rect-stride-error)'
cmd '(rect-bounds-error)'
cmd '(rect-overlap-error)'
keys '(range-smoke)\n'
clocks 50000000
clocks 50000000
clocks 50000000
screen
cmd ':quit'
finish "$scratch/blocks.img"

expect 2 'LISP> :load /BLOCK/RANGE.LSP' 'all(.[]; startswith("Error:") | not)'
expect_lines 3 'LISP> (range-probe)' 'LISP>' '(0 19 0 233 53 7 9)'
expect_lines 4 'LISP> (copy-string-range "x" 2 "x" 0 1)' 'LISP>' \
    'Error: index-error: sequence range is out of bounds'
expect_lines 5 'LISP> (fill-vector-range 4096 0 8 1)' 'LISP>' \
    'Error: type-error: wrong sequence type for range operation'
expect_lines 6 'LISP> (rect-probe)' 'LISP>' '(1 9 9 1 9 7 1 0 7 7)'
expect_lines 7 'LISP> (rect-stride-error)' 'LISP>' \
    'Error: index-error: rectangle stride is below its width'
expect_lines 8 'LISP> (rect-bounds-error)' 'LISP>' 'Error: index-error: rectangle is out of bounds'
expect_lines 9 'LISP> (rect-overlap-error)' 'LISP>' \
    'Error: index-error: overlapping rectangles need equal strides'
expect_lines 10 'LISP> (range-smoke)' 'LISP>' '(T T T T T T)'
expect_lines 11 'LISP> :quit' '/>' 'exit 0'

echo 'block access: guest C/HolyC32 ELF parity, residuals, exact replies, libc, Lisp ranges and rectangles passed'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
