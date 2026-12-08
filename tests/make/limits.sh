# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Sourced by run.sh: the parser's fixed limits (spec/tools/make-v1.md#limits). Each limit is
# reached without an error, and one past it is the error that names it.

# repeat N TEXT: TEXT N times.
repeat() {
    awk -v n="$1" -v text="$2" 'BEGIN { for (i = 0; i < n; i++) printf "%s", text }'
}

# numbered N FORMAT: FORMAT printed for 1 to N, with %d the number.
numbered() {
    awk -v n="$1" -v format="$2" 'BEGIN { for (i = 1; i <= n; i++) printf format, i }'
}

# limit_ok NAME: the case's MAKEFILE, from standard input, parses and its first target, x, is up
# to date.
limit_ok() {
    new_case "$1"
    makefile
    run_make
    printf "make: 'x' is up to date.\n" | want_out
    verify 0
}

# limit_error NAME MESSAGE: the case's MAKEFILE, from standard input, stops with MESSAGE.
limit_error() {
    new_case "$1"
    makefile
    run_make
    printf '%s\n' "$2" | want_err
    verify 1
}

# Lines: 1,024 bytes are read and 1,025 are an error, even in a comment.
{ printf 'x:\n#'; repeat 1023 c; printf '\n'; } | limit_ok line_1024
{ printf 'x:\n#'; repeat 1024 c; printf '\n'; } | limit_error line_1025 "make: MAKEFILE:2: line longer than 1024 bytes"
{ printf 'x:\n#'; repeat 1024 c; } | limit_error line_1025_last "make: MAKEFILE:2: line longer than 1024 bytes"

# Expansion: 4,096 bytes and 4,097.
expanded() {
    printf 'A = '
    repeat 1000 a
    printf '\nB = $(A)$(A)$(A)$(A)\nC = $(B)'
    repeat 96 c
    printf '\nD = $(C)%s\nx:\n' "$1"
}
expanded '' | limit_ok expanded_4096
expanded d | limit_error expanded_4097 "make: MAKEFILE:4: line longer than 4096 bytes after expansion"

# Variables: 64 names, and a redefinition takes no new slot.
{ numbered 64 'V%d = 1\n'; printf 'V1 = 2\nx:\n'; } | limit_ok variables_64
{ numbered 65 'V%d = 1\n'; printf 'x:\n'; } | limit_error variables_65 "make: MAKEFILE:65: more than 64 variables"

# Rules and targets: 256 of each.
{ printf 'x:\n'; numbered 255 't%d:\n'; } | limit_ok rules_256
{ printf 'x:\n'; numbered 256 't%d:\n'; } | limit_error rules_257 "make: MAKEFILE:257: more than 256 rules"
# The second rule's line starts with its first target: a space there would read as a command.
{ printf 'x'; numbered 127 ' a%d'; printf ':\n'; numbered 128 'b%d '; printf ':\n'; } | limit_ok targets_256
{ printf 'x'; numbered 127 ' a%d'; printf ':\n'; numbered 128 'b%d '; printf 'c:\n'; } |
    limit_error targets_257 "make: MAKEFILE:2: more than 256 targets"

# Dependencies of one rule: 128.
{ printf 'x:'; numbered 128 ' d%d'; printf '\n'; numbered 128 'd%d:\n'; } | limit_ok dependencies_128
{ printf 'x:'; numbered 129 ' d%d'; printf '\n'; } |
    limit_error dependencies_129 "make: MAKEFILE:1: more than 128 dependencies"

# Commands of one rule: 32. A target named y keeps them from running.
{ printf 'x:\ny:\n'; repeat 32 '\ttrue\n'; } | limit_ok commands_32
{ printf 'x:\ny:\n'; repeat 33 '\ttrue\n'; } | limit_error commands_33 "make: MAKEFILE:35: more than 32 commands"

# Words of one command: 128.
{ printf 'x:\ny:\n\ttrue'; repeat 127 ' w'; printf '\n'; } | limit_ok words_128
{ printf 'x:\ny:\n\ttrue'; repeat 128 ' w'; printf '\n'; } | limit_error words_129 "make: MAKEFILE:3: more than 128 words"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
