#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

set -eu

if [ "$#" -ne 2 ]; then
    printf 'Usage: sh build-demo-runtime.sh maze|robo|factory OUTPUT\n' >&2
    exit 2
fi

flavor=$1
output=$2
demo=examples/lisp
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

python3 - "$flavor" "$scratch/primitives.c" <<'PY'
from pathlib import Path
import sys

builtins = {
    "factory": [("%RM-MAP", "rm_map"), ("%RM-FRAME", "rm_frame"),
                ("%RM-INPUT", "rm_input"), ("%RM-CLOSE", "rm_close")],
    "maze": [("%MAZE-KEY", "maze_key"), ("%MAZE-PLAY", "maze_play")],
    "robo": [("%SOCCER-EVAL", "robo_soccer_eval"), ("%SOCCER-REPLAY", "robo_soccer_replay"),
             ("%SOCCER-SCREEN", "robo_soccer_screen")],
}[sys.argv[1]]
source = Path("system/lisp/primitives.c").read_text()
anchor = "static const BuiltinEntry builtins[] = {\n"
if source.count(anchor) != 1:
    raise SystemExit("Cannot locate the Lisp primitive table")
declarations = "".join(f"LispValue {name}(LispWorld *, const char *, LispValue);\n"
                       for _, name in builtins)
entries = "".join(f'    {{"{key}", {name}}},\n' for key, name in builtins)
Path(sys.argv[2]).write_text(source.replace(anchor, declarations + anchor + entries))
PY

{
    printf '%s\n' '#define LISP_APPLICATION 1'
    cat system/lisp/repl.c
} > "$scratch/repl.c"

case "$flavor" in
    factory)
        python3 "$demo/robo-maze/art.py" > "$scratch/factory-art.h"
        set -- compiler/runtime/print.c "$demo"/robo-maze/*.c "$demo"/robo-maze/audio/*.c
        cp "$demo/robo-maze/lisp_device_config.h" "$scratch/lisp_device_config.h"
        ;;
    maze)
        set -- "$demo/maze-launch.c" "$demo/maze-3d-input.c" "$demo/maze-cute-play.c" \
               "$demo/maze-cute-scene.c"
        ;;
    robo)
        python3 "$demo/robo-soccer/pitch-art.py" > "$scratch/pitch-art.h"
        python3 "$demo/robo-soccer/music-score.py" > "$scratch/music-score.h"
        set -- "$demo"/robo-soccer/*.c
        ;;
esac
if [ "$flavor" = factory ]; then
    {
        printf '%s\n' '#include "robo-maze/slots.h"' '#define BAND_FIRST rm_slot_band(0)' \
            '#define BAND_SECOND rm_slot_band(1)'
        cat system/lisp/band_storage.c
    } > "$scratch/band_storage.c"
fi
for source in system/lisp/*.c; do
    case "$source" in
        */primitives.c) set -- "$@" "$scratch/primitives.c" ;;
        */repl.c)
            if [ "$flavor" != factory ]; then
                set -- "$@" "$scratch/repl.c"
            fi
            ;;
        */band_storage.c)
            if [ "$flavor" = factory ]; then
                set -- "$@" "$scratch/band_storage.c"
            else
                set -- "$@" "$source"
            fi
            ;;
        *) set -- "$@" "$source" ;;
    esac
done
build/cons32cc --compile-all -c -I kernel/include -I "$scratch" -I system/lisp/device -I system/lisp \
    -I "$demo" -o "$scratch/runtime.o" "$@" "$demo/demo-start.c" \
    system/lisp/device/*.c system/lisp/device/*.HC
build/cons32-ld --libc build/libc.o -o "$output" "$scratch/runtime.o" build/libgfx.o build/libsnd.o

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
