#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: profile.sh MCP KERNEL-V5.1 DISK-TOOL SYSTEM-IMG PROFILE-TASK
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
profile_task=$5
here=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"profile-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
# Long enough for SHELL to boot and wait, so the first inspect sees the idle task.
STEP_CLOCKS=18000000

# shellcheck source=tests/integration/kernel/session.sh
. "$here/session.sh"

cp "$system_img" "$scratch/profile.img"
"$disk_tool" "$scratch/profile.img" put "$profile_task" /PROFILE

start profile
call cpu_inspect
cmd 'run ./PROFILE'
cmd 'run ./PROFILE guard'
cmd 'run ./PROFILE legacy'
call crash_report
cmd 'run ./PROFILE fatal'
call crash_report
cmd 'run ./PROFILE address'
call crash_report
cmd 'run ./PROFILE locked'
call crash_report
cmd 'run ./PROFILE opcode'
call crash_report
cmd 'run ./PROFILE error'
call crash_report
call cpu_inspect
finish "$scratch/profile.img"

expect_lines 1 '/> run ./PROFILE' '/>' 'exit 71'
expect 2 '/> run ./PROFILE guard' 'any(.[]; . == "exit 72")'
expect 3 '/> run ./PROFILE legacy' 'any(.[]; . == "exit 73")'

jq -e -s '
    def response(id): map(select(.id == id))[0].result.structuredContent;
    def strict_pc(id):
        response(id).lines | map(select(startswith("STRICT-PC "))) | last | split(" ")[1] |
        explode | reduce .[] as $digit (0; . * 16 + ($digit - (if $digit >= 97 then 87 else 48 end)));
    def crash(id): response(id).crash;
    (strict_pc(1004)) as $fatal_pc |
    (strict_pc(1005)) as $wrong_pc |
    (strict_pc(1006)) as $locked_pc |
    (strict_pc(1007)) as $changed_opcode |
    response(2001).native.bus_profile == 1 and response(2001).native.fault_control == 1 and
    response(2002).kernel and (response(2002) | has("crash") | not) and
    (crash(2003) | .reason == 14 and .record_version == 2 and .refusal_cause == 257 and
        .pc == $fatal_pc and .fault_address == 4026912768 and .ie == 1) and
    (crash(2004) | .sequence == 2 and .reason == 14 and .refusal_cause == 257 and
        .pc == $wrong_pc and .fault_address == 4026867716 and .ie == 1) and
    (crash(2005) | .sequence == 3 and .reason == 14 and .refusal_cause == 257 and
        .pc == $locked_pc and .fault_address == 4026912768 and .ie == 0) and
    (crash(2006) | .sequence == 4 and .reason == 14 and .refusal_cause == 1 and
        .pc == $changed_opcode and .fault_address == 4026908676) and
    (crash(2007) | .sequence == 5 and .reason == 12 and .refusal_cause == 0 and
        .fault_address == 4026925056) and
    (response(2008).native | .fault_control == 1 and .fault_count == 0 and .clock_high_latch == 0)
' "$out" >/dev/null || fail "Crash or idle context mismatch: $(jq -c 'select(.id >= 2001)' "$out")"

echo "Kernel: task-local context, audited strict guard, versioned copies and fatal traps passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
