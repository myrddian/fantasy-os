#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Enforce the size limits in docs/coding-standard.md.
# Usage: sh scripts/check-structure.sh [ROOT]
# Exits 1 when a hard limit is exceeded. Soft limits only print warnings.

root=${1:-.}
cd "$root" || exit 2

FILE_SOFT=375
FILE_HARD=400
FUNC_SOFT=60
FUNC_HARD=100
LINE_HARD=120

files=$(find hardware simulator microcode native toolchain mcp compiler kernel boot system examples tools tests \
    scripts -type f \( -name '*.c' -o -name '*.h' -o -name '*.HC' -o -name '*.odin' -o -name '*.sh' \
    -o -name '*.uasm' -o -name '*.s32' \) 2>/dev/null | sort)
if [ -z "$files" ]; then
    echo "check-structure: no source files found under $root" >&2
    exit 2
fi

# One awk pass reports every file. Function bodies follow the brace rules in the standard:
# C function braces open in column 0 and Odin procedures are declared at top level.
# shellcheck disable=SC2086
awk -v file_soft="$FILE_SOFT" -v file_hard="$FILE_HARD" \
    -v func_soft="$FUNC_SOFT" -v func_hard="$FUNC_HARD" -v line_hard="$LINE_HARD" '
function report(level, message) {
    printf "%s: %s\n", level, message
    if (level == "error") {
        errors++
    } else {
        warnings++
    }
}
function finish_file() {
    if (current == "") {
        return
    }
    if (lines > file_hard) {
        report("error", current ": " lines " lines exceeds the " file_hard "-line file limit")
    } else if (lines > file_soft) {
        report("warning", current ": " lines " lines, consider splitting past " file_soft)
    }
}
FNR == 1 {
    finish_file()
    current = FILENAME
    lines = 0
    start = 0
    pending = ""
    is_c = current ~ /\.([ch]|HC)$/
    is_odin = current ~ /\.odin$/
}
{
    lines++
    # URLs and test fixtures, such as exact protocol frames, may run long.
    if (length($0) > line_hard && $0 !~ /https?:\/\// && current !~ /^tests\//) {
        report("error", current ":" FNR ": line exceeds " line_hard " columns")
    }
}
is_c && /^[A-Za-z_].*\(/ && $0 !~ /;$/ {
    name = $0
    sub(/\(.*/, "", name)
    sub(/.*[ *]/, "", name)
}
is_c && /^\{/ {
    start = FNR
}
is_odin && /^[A-Za-z_][A-Za-z0-9_]* :: proc/ {
    name = $1
    if ($0 ~ /\{$/) {
        start = FNR
    } else {
        pending = name
    }
}
is_odin && pending != "" && /^\).*\{$/ {
    start = FNR
    pending = ""
}
/^\}/ && start {
    size = FNR - start + 1
    where = current ":" start
    if (size > func_hard) {
        report("error", where ": " name " is " size " lines, over the " func_hard "-line limit")
    } else if (size > func_soft) {
        report("warning", where ": " name " is " size " lines, consider splitting past " func_soft)
    }
    start = 0
}
END {
    finish_file()
    printf "check-structure: %d error(s), %d warning(s)\n", errors, warnings
    exit errors > 0
}
' $files

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
