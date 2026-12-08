#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

compiler=$1
assembler=$2
runner=$3
fixture=$(dirname "$0")/loop-cache/fixture.c
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

compile() {
    image=$1
    shift
    "$compiler" --compile-all --isa=6 -nostart "$@" "$fixture" -o "$scratch/$image.c32n"
    "$compiler" --compile-all --isa=6 -nostart "$@" -S "$fixture" -o "$scratch/$image.s32"
    "$assembler" asm "$scratch/$image.s32" > "$scratch/$image-from-asm.c32n"
    cmp "$scratch/$image.c32n" "$scratch/$image-from-asm.c32n"
}

compile default --no-stack-locals --no-ssa
compile cached --cache-loop-locals
"$runner" "$scratch/default.c32n" "$scratch/cached.c32n"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
