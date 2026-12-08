#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: tools_help.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# HELP and the pages in /SYS/HELP (system/tools/help.HC, system/help, ADR 0015). The host checks
# that every program in /BIN, a directory aside, has a page whose first line is its usage line,
# that the index names it and that no line passes 78 columns, so a tool added without a page fails
# here. HELP then runs from the shell on the real kernel through MCP, and its output is compared
# with the page files.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM
root=$(dirname "$0")/../../..

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"tools-help-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000 # one shell built-in, or loading and running one tool

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

# The pages on the disk: the programs in /BIN have one each, and the files are the ones in
# system/help.
"$disk_tool" "$system_img" ls /SYS/HELP | cut -f 1 >"$scratch/pages"
"$disk_tool" "$system_img" ls /BIN | cut -f 1 | grep -v '/$' >"$scratch/programs"
[ "$(wc -l <"$scratch/programs")" -ge 14 ] || fail "/BIN holds too few programs: $(cat "$scratch/programs")"
grep -qx 'INDEX.TXT' "$scratch/pages" || fail "no /SYS/HELP/INDEX.TXT"
while IFS= read -r program; do
    grep -qx "$program.TXT" "$scratch/pages" || fail "/BIN/$program has no page in /SYS/HELP"
    grep -qw "$program" "$root/system/help/INDEX.TXT" || fail "the index does not name $program"
    "$disk_tool" "$system_img" get "/SYS/HELP/$program.TXT" "$scratch/$program.TXT"
    cmp -s "$scratch/$program.TXT" "$root/system/help/$program.TXT" || fail "$program.TXT differs from system/help"
    head -n 1 "$scratch/$program.TXT" | grep -q '^usage: ' || fail "$program.TXT does not start with a usage line"
done <"$scratch/programs"
[ "$(awk 'length > 78' "$root"/system/help/*.TXT | wc -l)" -eq 0 ] || fail "a help line is over 78 columns"

# A tool's page starts with the usage line its source prints.
for tool in ls cp mv rm mkdir hexdump grep more help fsck mem find cmp stat lines search cat; do
    upper=$(echo "$tool" | tr a-z A-Z)
    want=$(sed -n "s/^#define ${upper}_USAGE \"\\(.*\\)\"\$/usage: \\1/p" "$root/system/tools/$tool.HC")
    [ -n "$want" ] || fail "no usage line in system/tools/$tool.HC"
    [ "$(head -n 1 "$root/system/help/$upper.TXT")" = "$want" ] || fail "$upper.TXT: first line is not '$want'"
done
want=$(sed -n 's/^#define VI_USAGE "\(.*\)"$/usage: \1/p' "$root/system/tools/vi/vi.HC")
[ -n "$want" ] || fail "no usage line in system/tools/vi/vi.HC"
[ "$(head -n 1 "$root/system/help/VI.TXT")" = "$want" ] || fail "VI.TXT: first line is not '$want'"

# CC, LD and MAKE pages name the options of the real usage text.
for option in --check -nostart --compile-all; do grep -q -e "$option" "$root/system/help/CC.TXT" || fail "CC.TXT lacks $option"; done
grep -q -e "--library" "$root/system/help/LD.TXT" || fail "LD.TXT lacks --library"
head -n 1 "$root/system/help/MAKE.TXT" | grep -qx "usage: make \[-f FILE\] \[TARGET\]" || fail "MAKE.TXT usage line"

# expect_page STEP LINE FILE: the lines after LINE are the lines of FILE, then "exit 0" and the prompt.
expect_page() {
    page_step=$1
    page_prompt_line=$2
    page_file=$3
    set --
    while IFS= read -r page_line; do
        set -- "$@" "$page_line"
    done <"$page_file"
    expect_lines "$page_step" "$page_prompt_line" '/>' "$@" "exit 0"
}

start help
cmd 'run HELP' 30000000
cmd 'run HELP grep' 20000000
cmd 'run HELP Shell' 30000000
cmd 'run HELP nope'
cmd 'run HELP ../BIN/SHELL'
cmd 'run HELP grep ls'
cmd 'run HELP index' 30000000
cmd 'run HELP -x'
cmd 'run HELP -- grep' 20000000
cmd 'run HELP --' 30000000
finish

expect_page 1 '/> run HELP' "$root/system/help/INDEX.TXT"
expect_page 2 '/> run HELP grep' "$root/system/help/GREP.TXT"
expect_page 3 '/> run HELP Shell' "$root/system/help/SHELL.TXT"
expect_lines 4 '/> run HELP nope' '/>' "error: no help for 'nope'" "exit 1"
expect_lines 5 '/> run HELP ../BIN/SHELL' '/>' "error: no help for '../BIN/SHELL'" "exit 1"
expect_lines 6 '/> run HELP grep ls' '/>' "usage: help [NAME]" "exit 1"
expect_page 7 '/> run HELP index' "$root/system/help/INDEX.TXT"

expect_lines 8 '/> run HELP -x' '/>' "usage: help [NAME]" "exit 1"
expect_page 9 '/> run HELP -- grep' "$root/system/help/GREP.TXT"
expect_page 10 '/> run HELP --' "$root/system/help/INDEX.TXT"

echo "tools_help: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
