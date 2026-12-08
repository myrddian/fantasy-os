#!/bin/sh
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
