#!/bin/sh
# Usage: desktop.sh DESKTOP DISK-TOOL KERNEL SYSTEM-IMG
set -eu
. "$(dirname "$0")/../disk_export.sh"
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$1" --once --vblanks 180 \
    --disk "$4" --disk-out "$scratch/out.img" "$3"
shrink_export "$scratch/out.img"
"$2" "$scratch/out.img" get /SOUND.OK "$scratch/result"
printf 'OK\n' >"$scratch/expected"
cmp "$scratch/result" "$scratch/expected"
