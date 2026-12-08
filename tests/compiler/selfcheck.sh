#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Self-check of a tool in the compiler's subset. Usage:
#     sh tests/compiler/selfcheck.sh IMAGE MONITOR [TOOL DIR]
#
# IMAGE is the tool compiled by cons32cc in C mode with the stub portability layer
# (compiler/sys_stub.c), whose every entry point calls abort. The image must load, start and
# reach its first host request, which halts with TOS DEADBEEF. main is called with no
# arguments, so that request is the tool's usage or "no input files" diagnostic. TOOL names it
# in messages and DIR holds its sources: "compiler" and compiler/ by default, or "ld" and
# tools/ld for the linker.
#
# The image cannot show a call of a runtime function outside the compiler's subset, since the
# runtime links them all, so the sources in DIR are also searched for those calls and headers,
# except the portability layers sys_host.c and sys_cons32.c.
set -u

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)

image=$1
monitor=$2
tool=${3:-compiler}
dir=${4:-compiler}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

for file in "$root/$dir"/*.c "$root/$dir"/*.h; do
    # The portability layers for the host and for CONS-32 are the files allowed outside it.
    case "$(basename "$file")" in
        sys_host.c | sys_cons32.c) continue ;;
    esac
    # Comment lines (starting with /* or *) may name these functions.
    if grep -vE '^[[:space:]]*(/[*]|[*])' "$file" |
        grep -E '(^|[^A-Za-z0-9_])(calloc|exit|abs|Print|cons32_[a-z_]+) *\(' ||
        grep -nE '^#include <(stdio|cons32)\.h>' "$file"; then
        echo "FAIL $tool self-check: $file steps outside the compiler's library subset" >&2
        exit 1
    fi
done

size=$(wc -c < "$image" | tr -d ' ')
status=0
"$monitor" --native "$image" --max-clocks 50000000 > "$scratch/run.out" 2> "$scratch/run.err" ||
    status=$?
if [ "$status" -ne 0 ]; then
    echo "FAIL $tool self-check: run failed: $(head -n 1 "$scratch/run.err")" >&2
    exit 1
fi
if ! grep -q '^Halted at ' "$scratch/run.out"; then
    echo "FAIL $tool self-check: did not halt" >&2
    exit 1
fi
if ! grep -q ' TOS=DEADBEEF$' "$scratch/run.out"; then
    echo "FAIL $tool self-check: expected TOS=DEADBEEF, got: $(grep ' TOS=' "$scratch/run.out")" >&2
    exit 1
fi
echo "$tool self-check: $size-byte image halted with TOS=DEADBEEF"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
