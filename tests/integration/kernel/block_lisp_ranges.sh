#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Every Lisp byte-vector copy and fill case of block-access/range.lsp against its byte loop:
# lengths around the libc crossovers, start offsets 0-3 on both sides, disjoint and overlapping
# in both directions. The bootstrap interpreter needs over a billion clocks, so this runs in
# make test-slow; make test-block-access runs a few of the cases.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
lisp=$5
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"block-lisp-ranges","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000
. "$here/session.sh"

# run_for CLOCKS: runs CLOCKS in steps of at most 50,000,000, the tool's limit.
run_for() {
    left=$1
    while [ "$left" -gt 50000000 ]; do
        clocks 50000000
        left=$((left - 50000000))
    done
    clocks "$left"
}

cp "$system_img" "$scratch/ranges.img"
"$disk_tool" "$scratch/ranges.img" mkdir /BLOCK
"$disk_tool" "$scratch/ranges.img" put "$here/block-access/range.lsp" /BLOCK/range.lsp
"$disk_tool" "$scratch/ranges.img" put "$lisp" /BIN/LISP51

start lisp
keys 'run lisp51 --no-debugger '
clocks "$STEP_CLOCKS"
keys '--seed\n'
run_for 200000000
screen
cmd ':load /BLOCK/RANGE.LSP'
keys '(copy-check)\n'
run_for 1100000000
screen
keys '(fill-check)\n'
run_for 500000000
screen
cmd ':quit'
finish "$scratch/ranges.img"

expect 2 'LISP> :load /BLOCK/RANGE.LSP' 'all(.[]; startswith("Error:") | not)'
expect_lines 3 'LISP> (copy-check)' 'LISP>' '(60 NIL)'
expect_lines 4 'LISP> (fill-check)' 'LISP>' '(32 NIL)'
expect_lines 5 'LISP> :quit' '/>' 'exit 0'

echo 'block lisp ranges: 60 byte-vector copies and 32 fills match their byte loops'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
