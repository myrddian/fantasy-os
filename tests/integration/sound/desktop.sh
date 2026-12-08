#!/bin/sh
# Usage: desktop.sh DESKTOP DISK-TOOL KERNEL SYSTEM-IMG
set -eu
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

# Allow the disk boot and both demo checks to finish. The desktop exits when the guest halts.
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$1" --once --vblanks 400 \
    --disk "$4" --disk-out "$scratch/out.img" "$3"
"$2" "$scratch/out.img" get /SOUND.OK "$scratch/result"
printf 'OK\n' >"$scratch/expected"
cmp "$scratch/result" "$scratch/expected"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
