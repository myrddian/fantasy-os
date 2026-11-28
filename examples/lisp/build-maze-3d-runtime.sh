#!/bin/sh
set -eu

if [ "$#" -ne 2 ]; then
    printf '%s\n' "usage: sh build-maze-3d-runtime.sh AV-CHECKOUT ABSOLUTE-OUTPUT" >&2
    exit 2
fi

demo=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
checkout=$(CDPATH='' cd -- "$1" && pwd)
case "$2" in
    /*) output=$2 ;;
    *) printf '%s\n' "The runtime output path must be absolute." >&2; exit 2 ;;
esac
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

make -C "$checkout" build/programs/LISPAV
python3 - "$checkout/system/lisp" "$scratch" <<'PY'
from pathlib import Path
import sys

source, dest = map(Path, sys.argv[1:])
changes = {
    "primitives.c": (
        ("typedef LispValue (*Builtin)",
         "LispValue maze_key(LispWorld *, const char *, LispValue);\n"
         "LispValue maze_play(LispWorld *, const char *, LispValue);\n\n"),
        ("static const BuiltinEntry builtins[] = {\n",
         '    {"%MAZE-KEY", maze_key}, {"%MAZE-PLAY", maze_play},\n'),
    ),
    "eval.c": (
        ("static const LispForm forms[] = {\n", '    {"%MAZE-WHILE", FRAME_LOOP, 2, false},\n'),
    ),
    "loops.c": (
        ("void lisp_loop_step(", "void maze_while_step(LispWorld *, LispProcess *, LispFrame *);\n\n"),
        ("void lisp_loop_step(LispWorld *world, LispProcess *process, LispFrame *frame)\n{\n",
         "    if (frame->mode == 2) {\n        maze_while_step(world, process, frame);\n        return;\n    }\n"),
    ),
}
for name, replacements in changes.items():
    text = (source / name).read_text()
    for anchor, insertion in replacements:
        if text.count(anchor) != 1:
            raise SystemExit(f"Unsupported CONS-32 Lisp runtime source in {name}")
        text = text.replace(anchor, insertion + anchor if not anchor.endswith("\n") else anchor + insertion)
    (dest / name).write_text(text)
PY

cd "$checkout"
set --
for file in system/lisp/*.c; do
    case "$file" in
        */primitives.c|*/eval.c|*/loops.c) set -- "$@" "$scratch/${file##*/}" ;;
        *) set -- "$@" "$file" ;;
    esac
done
build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/lisp/device \
    -I system/lisp -o "$scratch/maze-runtime.o" "$@" system/lisp/device/*.c \
    system/lisp/device/*.HC "$demo/maze-3d-input.c" \
    "$demo/maze-cute-play.c" "$demo/maze-cute-scene.c"
build/cons32-ld --libc build/libc.o -o "$output" "$scratch/maze-runtime.o" \
    build/libgfx.o build/libsnd.o
