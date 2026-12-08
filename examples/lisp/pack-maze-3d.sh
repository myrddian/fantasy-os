#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

if [ "$#" -ne 2 ] || [ -e "$2" ]; then
    printf 'Usage: sh pack-maze-3d.sh CHECKOUT NEW-IMAGE\n' >&2
    exit 2
fi

checkout=$(CDPATH='' cd -- "$1" && pwd)
mkdir -p -- "$(dirname -- "$2")"
make -C "$checkout" build/system.img build/cons32-desktop build/kernel.c32n
cp "$checkout/build/system.img" "$2"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
