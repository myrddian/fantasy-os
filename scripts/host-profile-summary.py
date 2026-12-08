# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Summarize the main-thread call tree of a macOS sample trace as CSV."""
import argparse
import csv
import re
import sys
from collections import Counter
from pathlib import Path


def profile(path):
    inclusive = Counter()
    exclusive = Counter()
    ancestors = {}
    total = None
    for line in path.read_text().splitlines():
        if total is None:
            match = re.match(r'^    (\d+) Thread_.*com\.apple\.main-thread', line)
            if match:
                total = int(match[1])
            continue
        if not line.strip() or ' Thread_' in line or not line.startswith('    '):
            break
        match = re.match(r'^([ +!:|]+)(\d+) (.+?)  \(in ', line)
        if not match:
            raise ValueError(f'Unrecognized stack line: {line}')
        prefix, samples, symbol = match.groups()
        level = (len(prefix) - 4) // 2
        count = int(samples)
        if level > 1:
            exclusive[ancestors[level - 1]] -= count
        if symbol not in (ancestors[k] for k in range(1, level)):
            inclusive[symbol] += count
        exclusive[symbol] += count
        ancestors[level] = symbol
    if not total or sum(exclusive.values()) != total or min(exclusive.values()) < 0:
        raise ValueError(f'Incomplete call tree in {path}')
    return total, inclusive, exclusive


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("traces", nargs="+", type=Path, help="text output from macOS sample")
    args = parser.parse_args()
    out = csv.writer(sys.stdout)
    out.writerow([
        "trace", "main_thread_samples", "function", "inclusive_samples",
        "self_samples", "inclusive_pct", "self_pct",
    ])
    for path in args.traces:
        total, inclusive, exclusive = profile(path)
        for symbol, count in inclusive.most_common():
            own = exclusive[symbol]
            out.writerow([
                str(path), total, symbol, count, own,
                f"{100 * count / total:.2f}", f"{100 * own / total:.2f}",
            ])


if __name__ == "__main__":
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
