#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run at the repository root after building build/libcons32.a.
set -eu

output=${1:-build/sequencer-present}
mkdir -p "$output"
"${CC:-cc}" -std=c17 -O2 -Wall -Wextra -Werror \
    -I hardware/include -I hardware/cpu -I hardware/devices -I tests/components \
    tests/benchmarks/sequencer-present.c tests/benchmarks/sequencer-present-frame.c \
    tests/components/cpu_harness.c build/libcons32.a -o "$output/present"
"$output/present" > "$output/matrix.tsv"
"$output/present" deadline > "$output/deadline.tsv"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
