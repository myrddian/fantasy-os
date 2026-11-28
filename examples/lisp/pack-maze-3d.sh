#!/bin/sh
set -eu

if [ "$#" -ne 2 ]; then
    printf '%s\n' "usage: sh pack-maze-3d.sh AV-CHECKOUT OUTPUT-IMAGE" >&2
    exit 2
fi

demo=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
checkout=$(CDPATH='' cd -- "$1" && pwd)

if [ -e "$2" ]; then
    printf 'Choose a new output image path: %s\n' "$2" >&2
    exit 1
fi

parent=$(CDPATH='' cd -- "$(dirname -- "$2")" && pwd)
scratch=$(mktemp -d "$parent/.maze-3d.XXXXXX")
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

make -C "$checkout" build/lisp-device.img build/cons32-desktop build/kernel.c32n
python3 "$demo/maze-3d-assets.py" "$scratch/SCENE.LSP"
python3 "$demo/maze-cute-assets.py" >> "$scratch/SCENE.LSP"
cat "$demo/maze-3d.lsp" "$demo/maze-cute.lsp" > "$scratch/MAZE3D.LSP"
sh "$demo/build-maze-3d-runtime.sh" "$checkout" "$scratch/LISPAV"

disk="$checkout/build/cons32-disk"
image="$scratch/maze-3d.img"
cp "$checkout/build/lisp-device.img" "$image"
"$disk" "$image" rm /BIN/LISPAV
"$disk" "$image" put "$scratch/LISPAV" /BIN/LISPAV
"$disk" "$image" put "$demo/maze-gp.lsp" /MAZE.LSP
"$disk" "$image" put "$scratch/SCENE.LSP" /SCENE.LSP
"$disk" "$image" put "$scratch/MAZE3D.LSP" /MAZE3D.LSP
mv "$image" "$2"
