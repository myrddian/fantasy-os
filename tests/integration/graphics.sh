#!/bin/sh
set -eu

monitor=$1
fixture=$2
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

"$monitor" --native "$fixture" --max-clocks 20000000 --frame "$scratch/fixture.ppm" > "$scratch/run"
grep -q '^Halted at ' "$scratch/run"
grep -q ' TOS=0000000F$' "$scratch/run"
test "$(wc -c < "$scratch/fixture.ppm" | tr -d '[:space:]')" = 921615

pixel() {
    od -An -tx1 -j "$((15 + 3 * (640 * $2 + $1)))" -N 3 "$scratch/fixture.ppm" |
        tr -d '[:space:]'
}

test "$(pixel 4 4)" = 24b600
test "$(pixel 9 9)" = 24b655
test "$(pixel 20 20)" = 000000
