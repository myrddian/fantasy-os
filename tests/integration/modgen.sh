#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: modgen.sh GENERATOR TEST.MOD
set -eu
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

"$1" >"$scratch/again.mod"
cmp "$2" "$scratch/again.mod"
[ "$(wc -c <"$2" | tr -d ' ')" = "$((1084 + 2 * 1024 + 32 + 64 + 2048))" ]
[ "$(dd if="$2" bs=1 skip=1080 count=4 2>/dev/null)" = M.K. ]
[ "$(od -An -tu1 -j 950 -N 1 "$2" | tr -d ' ')" = 2 ]
echo "modgen: deterministic two-pattern MOD"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
