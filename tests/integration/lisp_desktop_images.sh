#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Checks the images lisp_desktop.sh boots: a C32N v6 kernel, and a C32U v3 microstore that is
# the packed v6 build. Prints the count of assembled words other than HALT and of dispatch
# entries other than UNSET.
set -eu

kernel=$1
microcode=$2
scratch=$3

fail() {
    printf 'lisp desktop images: %s\n' "$*" >&2
    exit 1
}

image_header() {
    od -An -tx1 -N 8 "$1" | tr -d '[:space:]'
}
[ "$(image_header "$kernel")" = 4333324e06000000 ] || fail 'the cold kernel image is not C32N v6'
[ "$(image_header "$microcode")" = 4333325503000000 ] || fail 'the microstore image is not C32U v3'
microstore=$(od -An -v -tu1 -j 8 "$microcode" | awk '
    { for (i = 1; i <= NF; i++) {
        if (byte < 32768) {
            pos = byte % 8
            if ($i != (pos == 7 ? 96 : 0)) word_set = 1
            if (pos == 7 && word_set) { count++; last = int(byte / 8); word_set = 0 }
        } else if ($i != (byte % 2 == 0 ? 0 : 16)) {
            dispatch_set = 1
        }
        if (byte >= 32768 && byte % 2 == 1 && dispatch_set) { entries++; dispatch_set = 0 }
        byte++
    } }
    END {
        if (byte != 34816) exit 1
        printf "C32N v6 boot, C32U v3: %d non-HALT microwords through 0x%03X, %d dispatch entries\n",
               count, last, entries
    }') || fail 'the native microstore image has the wrong size'
build/cons32-microasm microcode/native/stack-v6.uasm > "$scratch/stack-v6.c32u"
cmp -s "$microcode" "$scratch/stack-v6.c32u" || fail 'the native microstore differs from the packed v6 build'
printf '%s\n' "$microstore"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
