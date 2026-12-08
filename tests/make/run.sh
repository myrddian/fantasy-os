#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# make tests. Usage: sh tests/make/run.sh MAKE
#
# MAKE is build/cons32-make (spec/tools/make-v1.md). Each case writes a MAKEFILE and its files in
# a fresh directory, sets their modification times with touch -t, so that no case depends on the
# timestamp resolution, runs MAKE there and compares its exact standard output, standard error
# and exit status. On the host a bare command name is found in PATH, which starts with small
# helper programs: mkcat OUT FILE... concatenates the files into OUT and status N exits with N.
# build.sh covers what is rebuilt, errors.sh every error and limits.sh the parser's limits.
set -u

make_tool=$1
case $make_tool in
/*) ;;
*) make_tool=$PWD/$make_tool ;;
esac
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

# Results go to a file, one line per check, because a case may run in a pipeline's subshell.
results=$scratch/results
: >"$results"

bin=$scratch/bin
mkdir "$bin"
cat >"$bin/mkcat" <<'EOF'
#!/bin/sh
out=$1
shift
cat "$@" >"$out"
EOF
cat >"$bin/status" <<'EOF'
#!/bin/sh
exit "$1"
EOF
chmod +x "$bin/mkcat" "$bin/status"

# new_case NAME: a fresh directory for one case, which becomes the working directory $work.
new_case() {
    name=$1
    work=$scratch/cases/$name
    mkdir -p "$work"
}

# makefile: the case's MAKEFILE, from standard input.
makefile() {
    cat >"$work/MAKEFILE"
}

# files STAMP NAME...: creates or touches each file in $work, with modification time STAMP
# ([[CC]YY]MMDDhhmm). A new file holds its own name and a newline.
files() {
    stamp=$1
    shift
    for f in "$@"; do
        if [ ! -e "$work/$f" ]; then
            printf '%s\n' "$f" >"$work/$f"
        fi
        touch -t "$stamp" "$work/$f"
    done
}

# run_make ARGS...: runs make in $work into $scratch/out and $scratch/err, and sets $status.
run_make() {
    status=0
    (cd "$work" && PATH="$bin:$PATH" "$make_tool" "$@") >"$scratch/out" 2>"$scratch/err" || status=$?
}

# want_out and want_err: the expected standard output and error, from standard input.
want_out() {
    cat >"$scratch/want-out"
}

want_err() {
    cat >"$scratch/want-err"
}

# verify STATUS: compares the last run with the expected status and streams, then clears them.
verify() {
    ok=1
    [ -f "$scratch/want-out" ] || : >"$scratch/want-out"
    [ -f "$scratch/want-err" ] || : >"$scratch/want-err"
    if [ "$status" -ne "$1" ]; then
        echo "FAIL make $name: exit status $status, want $1" >&2
        ok=0
    fi
    if ! cmp -s "$scratch/out" "$scratch/want-out"; then
        echo "FAIL make $name: standard output differs:" >&2
        diff "$scratch/want-out" "$scratch/out" >&2
        ok=0
    fi
    if ! cmp -s "$scratch/err" "$scratch/want-err"; then
        echo "FAIL make $name: standard error differs:" >&2
        diff "$scratch/want-err" "$scratch/err" >&2
        ok=0
    fi
    rm -f "$scratch/want-out" "$scratch/want-err"
    if [ "$ok" -eq 1 ]; then
        echo pass >>"$results"
    else
        echo fail >>"$results"
    fi
}

# check CONDITION MESSAGE: one more check of the current case.
check() {
    if eval "$1"; then
        echo pass >>"$results"
    else
        echo "FAIL make $name: $2" >&2
        echo fail >>"$results"
    fi
}

# shellcheck source=tests/make/build.sh
. "$here/build.sh"
# shellcheck source=tests/make/errors.sh
. "$here/errors.sh"
# shellcheck source=tests/make/limits.sh
. "$here/limits.sh"

passed=$(grep -c '^pass$' "$results")
failed=$(grep -c '^fail$' "$results")
if [ "$failed" -ne 0 ]; then
    echo "make: $failed failed, $passed passed" >&2
    exit 1
fi
echo "make: all $passed checks passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
