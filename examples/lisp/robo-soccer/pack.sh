#!/bin/sh
set -eu

if [ "$#" -ne 1 ] || [ -e "$1" ]; then
    printf 'Usage: sh pack.sh NEW-IMAGE\n' >&2
    exit 2
fi

demo=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
checkout=$(CDPATH='' cd -- "$demo/../../.." && pwd)
mkdir -p -- "$(dirname -- "$1")"
make -C "$checkout" build/system.img build/cons32-desktop build/kernel.c32n
cp "$checkout/build/system.img" "$1"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
