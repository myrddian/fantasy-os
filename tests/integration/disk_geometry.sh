#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: disk_geometry.sh IMAGE
# Prints the layout of a FAT image from its boot block (spec/disk/fat-v3.md#boot-block), the one
# place tests take sector numbers from: the table start, root start, data start and total sectors,
# then the last data cluster, the smaller of total - 1 and FFFD, on one line separated by spaces.
# A caller reads them with: set -- $(sh disk_geometry.sh IMAGE).
set -eu

[ $# -eq 1 ] || { echo "usage: disk_geometry.sh IMAGE" >&2; exit 2; }
# shellcheck disable=SC2046
set -- $(od -An -v -tu4 -j 8 -N 24 "$1")
[ $# -eq 6 ] || { echo "disk_geometry: no boot block" >&2; exit 1; }
last=$(($1 - 1))
[ "$last" -le $((0xFFFD)) ] || last=$((0xFFFD))
echo "$2 $4 $6 $1 $last"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
