#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Check that a normal compile and its read-only loop proof produce identical images.
set -eu

cc=$1
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM
fixture=tests/compiler/loop_stack/cases.c

check_report() {
    if ! grep -Eq "loop-stack $1 $2$" "$scratch/report"; then
        cat "$scratch/report" >&2
        echo "Missing loop stack result for $1: $2" >&2
        exit 1
    fi
}

for flag in '' '-S'; do
    # The loop-stack modes turn stack-resident locals and the SSA path off, so the plain build
    # does too.
    "$cc" --compile-all --isa=6 --no-stack-locals --no-ssa ${flag:+"$flag"} "$fixture" -o "$scratch/plain"
    "$cc" --compile-all --isa=6 ${flag:+"$flag"} --verify-loop-stacks "$fixture" \
        -o "$scratch/proven" 2> "$scratch/report"
    cmp "$scratch/plain" "$scratch/proven"
    check_report declared_array 'verified peak=[0-9]+ candidate=i .+'
    check_report parameter 'verified peak=[0-9]+ candidate=i .+'
    check_report alternate_entry 'declined alternate-entry'
    check_report bypassed_assignment 'verified peak=[0-9]+ candidate-none no-dominating-initialization'
    check_report uninitialized 'verified peak=[0-9]+ candidate-none no-dominating-initialization'
    check_report raw_pointer 'verified peak=[0-9]+ candidate-none unproven-memory'
    check_report raw_address 'verified peak=[0-9]+ candidate-none unproven-memory'
    check_report raw_intrinsic 'verified peak=[0-9]+ candidate-none raw-native'
    check_report address_escape 'verified peak=[0-9]+ candidate-none frame-address-escapes'
    check_report volatile_word 'verified peak=[0-9]+ candidate-none unproven-memory'
    check_report shadowed 'verified peak=[0-9]+ candidate=i .+'
    check_report unreachable 'declined unreachable-preheader'
done

"$cc" --compile-all --isa=6 --verify-loop-stacks tests/benchmarks/mix.c \
    -o "$scratch/mix.c32n" 2> "$scratch/report"
check_report sort 'verified peak=[0-9]+ candidate=j .+'
check_report sort 'verified peak=[0-9]+ candidate-none nested-loop'
echo "Loop stack compiler diagnostics and unchanged output checks passed."

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
