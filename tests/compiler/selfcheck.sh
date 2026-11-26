#!/bin/sh
# Compiler self-check. Usage: sh tests/compiler/selfcheck.sh IMAGE MONITOR
#
# IMAGE is the compiler compiled by itself in C mode with the stub portability layer
# (compiler/sys_stub.c), whose every entry point calls abort. The image must load, start and
# reach its first host request, which halts with TOS DEADBEEF. main is called with no
# arguments, so that request is the "no input files" diagnostic.
#
# The image cannot show a call of a runtime function outside the compiler's subset, since the
# runtime links them all, so the sources are also searched for those calls and headers.
set -u

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)

image=$1
monitor=$2
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

for file in "$root"/compiler/*.c "$root"/compiler/*.h; do
    [ "$(basename "$file")" = sys_host.c ] && continue
    # Comment lines (starting with /* or *) may name these functions.
    if grep -vE '^[[:space:]]*(/[*]|[*])' "$file" |
        grep -E '(^|[^A-Za-z0-9_])(calloc|exit|abs|Print|cons32_[a-z_]+) *\(' ||
        grep -nE '^#include <(stdio|cons32)\.h>' "$file"; then
        echo "FAIL compiler self-check: $file steps outside the compiler's library subset" >&2
        exit 1
    fi
done

size=$(wc -c < "$image" | tr -d ' ')
status=0
"$monitor" --native "$image" --max-clocks 50000000 > "$scratch/run.out" 2> "$scratch/run.err" ||
    status=$?
if [ "$status" -ne 0 ]; then
    echo "FAIL compiler self-check: run failed: $(head -n 1 "$scratch/run.err")" >&2
    exit 1
fi
if ! grep -q '^Halted at ' "$scratch/run.out"; then
    echo "FAIL compiler self-check: did not halt" >&2
    exit 1
fi
if ! grep -q ' TOS=DEADBEEF$' "$scratch/run.out"; then
    echo "FAIL compiler self-check: expected TOS=DEADBEEF, got: $(grep ' TOS=' "$scratch/run.out")" >&2
    exit 1
fi
echo "compiler self-check: $size-byte image halted with TOS=DEADBEEF"
