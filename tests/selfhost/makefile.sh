#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: makefile.sh "HEADER..." SOURCE...
# Writes to standard output the MAKEFILE of /SRC/CC on build/selfhost.img (ADR 0015, the
# self-hosting proof). The build generates it from the Makefile's list of CC's sources, so the two
# cannot drift. Each source compiles on its own with /BIN/CC, as the host's per-file build does,
# and /BIN/LD links the objects in the order given, which is the order the host links them in.
# The object list is split over several variables to keep every line of the file well under
# make's 1024-byte limit (spec/tools/make-v1.md#limits).
set -eu

PER_LINE=16 # objects in one OBJS line

headers=
for path in $1; do
    headers="$headers $(basename "$path")"
done
shift

echo "# /SRC/CC/MAKEFILE: CC, the compiler, built on CONS-32 from its own sources (ADR 0015)."
echo "# Generated from the Makefile's source list by tests/selfhost/makefile.sh."
echo "HEADERS =$headers"

part=0
count=0
line=
all=
for path in "$@"; do
    stem=$(basename "$path" .c)
    line="$line $stem.o"
    count=$((count + 1))
    if [ "$count" -eq "$PER_LINE" ]; then
        part=$((part + 1))
        echo "OBJS$part =$line"
        all="$all \$(OBJS$part)"
        count=0
        line=
    fi
done
if [ -n "$line" ]; then
    part=$((part + 1))
    echo "OBJS$part =$line"
    all="$all \$(OBJS$part)"
fi
echo "OBJS =$all"
echo
echo "CC: \$(OBJS)"
printf '\tLD -o CC $(OBJS)\n'
for path in "$@"; do
    stem=$(basename "$path" .c)
    echo
    echo "$stem.o: $stem.c \$(HEADERS)"
    printf '\tCC -o %s.o %s.c\n' "$stem" "$stem"
done

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
