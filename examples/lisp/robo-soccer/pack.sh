#!/bin/sh
set -eu

if [ "$#" -ne 1 ] || [ -e "$1" ]; then
    printf 'Usage: sh pack.sh NEW-IMAGE\n' >&2
    exit 2
fi

demo=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
checkout=$(CDPATH='' cd -- "$demo/../../.." && pwd)
mkdir -p -- "$(dirname -- "$1")"
parent=$(CDPATH='' cd -- "$(dirname -- "$1")" && pwd)
output="$parent/$(basename -- "$1")"
scratch=$(mktemp -d "$parent/.robo-soccer.XXXXXX")
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

cd "$checkout"
make build/system.img build/cons32-disk build/cons32-desktop build/cons32-mcp build/kernel.c32n \
    build/cons32cc build/cons32-ld build/libc.o build/libgfx.o build/libsnd.o

# This opt-in guest program owns its primitive table. The stock Lisp binaries use the stock table.
awk '
    /^static const BuiltinEntry builtins\[\] = \{$/ {
        count++
        print "LispValue robo_soccer_eval(LispWorld *, const char *, LispValue);"
        print "LispValue robo_soccer_replay(LispWorld *, const char *, LispValue);"
        print "LispValue robo_soccer_screen(LispWorld *, const char *, LispValue);"
        print
        print "    {\"%SOCCER-EVAL\", robo_soccer_eval},"
        print "    {\"%SOCCER-REPLAY\", robo_soccer_replay},"
        print "    {\"%SOCCER-SCREEN\", robo_soccer_screen},"
        next
    }
    { print }
    END { if (count != 1) exit 1 }
' system/lisp/primitives.c > "$scratch/primitives.c"

python3 "$demo/pitch-art.py" > "$scratch/pitch-art.h"
python3 "$demo/music-score.py" > "$scratch/music-score.h"
{
    printf '%s\n' '#define LISP_APPLICATION 1'
    cat system/lisp/repl.c
} > "$scratch/repl.c"
set --
for file in system/lisp/*.c; do
    case "$file" in
        */primitives.c) set -- "$@" "$scratch/primitives.c" ;;
        */repl.c) set -- "$@" "$scratch/repl.c" ;;
        *) set -- "$@" "$file" ;;
    esac
done

build/cons32cc --compile-all --isa=5 -c -I kernel/include -I system/lisp -I "$scratch" \
    -o "$scratch/robo-soccer.o" "$@" "$demo"/*.c
build/cons32-ld --libc build/libc.o -o "$scratch/ROBOLISP" "$scratch/robo-soccer.o" \
    build/libgfx.o build/libsnd.o
cat "$demo/../maze-gp.lsp" "$demo/training.lsp" > "$scratch/SOCCER.LSP"
awk '
    /^\(defun / {
        trainer = $2 ~ /^(mz-(random|nodes|depth|subtree|graft)|rs-(random|grow|candidate|better|tournament|breed))$/
        count += trainer
    }
    /^$/ { trainer = 0 }
    trainer
    END { if (count != 11) exit 1 }
' "$scratch/SOCCER.LSP" > "$scratch/TRAINER.LSP"

cp build/system.img "$scratch/soccer.img"
build/cons32-disk "$scratch/soccer.img" put "$scratch/ROBOLISP" /BIN/ROBOLISP
build/cons32-disk "$scratch/soccer.img" put "$scratch/SOCCER.LSP" /SOCCER.LSP
build/cons32-disk "$scratch/soccer.img" put "$demo/play.lsp" /PLAY.LSP
build/cons32-disk "$scratch/soccer.img" put "$scratch/TRAINER.LSP" /TRAINER.LSP
python3 "$demo/prepare-trainer.py" build/cons32-mcp build/kernel.c32n "$scratch/soccer.img" "$scratch/native.img"
build/cons32-disk "$scratch/native.img" get /TRAINER.C32M "$scratch/TRAINER.C32M"
mv "$scratch/native.img" "$output"
