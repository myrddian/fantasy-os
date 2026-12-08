#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Package one stock guest workload without building the full system disk.
set -eu
program=$1
image=$2
session=/DEMO/${program##*/}
trap 'rm -f "$image.tmp" "$image.cfg"' EXIT
build/cons32-disk "$image.tmp" format
build/cons32-disk "$image.tmp" mkdir /SYS
build/cons32-disk "$image.tmp" mkdir /DEMO
build/cons32-disk "$image.tmp" put "$program" "$session"
printf 'SESSION=%s\n' "$session" > "$image.cfg"
build/cons32-disk "$image.tmp" put "$image.cfg" /SYS/BOOT.CFG
mv "$image.tmp" "$image"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
