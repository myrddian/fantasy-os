# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# A/B tests of opt-in private leaf passes, sourced by run.sh. The A/B runs on the old path
# (--no-ssa): the SSA path's lowering already drops the frame of every function that needs none.

run_leaf_test() {
    option=$1
    if options_rejected "$option needs --compile-all and no -c" "$option" -c; then
        passed=$((passed + 1))
    else
        fail "$option ELF" "accepted optimization in an ELF object"
    fi

    source="$here/programs/$2.c"
    if ! "$cc" --compile-all --no-ssa "$source" -o "$scratch/default.c32n" 2> "$scratch/err" ||
        ! "$cc" --compile-all --no-ssa "$option" "$source" -o "$scratch/optimized.c32n" 2> "$scratch/err"; then
        fail "$option clocks" "compile failed: $(head -n 1 "$scratch/err")"
        return
    fi
    for form in default optimized; do
        if ! "$monitor" --native "$scratch/$form.c32n" --max-clocks 5000000 > "$scratch/$form.out" ||
            ! grep -q ' SP=00EFFFFC RP=01000000 .* TOS=0000600D$' "$scratch/$form.out"; then
            fail "$option clocks" "$form did not preserve the result and stack pointers"
            return
        fi
    done
    before=$(sed -n 's/^Halted at .* after \([0-9]*\) clocks .*/\1/p' "$scratch/default.out")
    after=$(sed -n 's/^Halted at .* after \([0-9]*\) clocks .*/\1/p' "$scratch/optimized.out")
    if [ -n "$before" ] && [ -n "$after" ] && [ "$before" -gt "$after" ]; then
        passed=$((passed + 1))
    else
        fail "$option clocks" "expected fewer edges with optimization, got $before and $after"
    fi
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
