# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Compare live timed sample effects with the scalar MOD interpreter's register intent."""

import csv
from collections import defaultdict
from pathlib import Path
import sys


def table(path):
    with path.open() as stream:
        return list(csv.DictReader(stream, delimiter='\t'))


def normalized(actions):
    result = {}
    rates = [0] * 8
    for deadline, stores in sorted(actions.items()):
        fields = []
        index = 0
        while index < len(stores):
            lane, reg, value = stores[index]
            following = [(target, field) for target, field, _ in stores[index + 1:index + 6]]
            if (reg == 4 and value == 0 and following == [(lane, field) for field in range(5)]
                    and stores[index + 5][2] == rates[lane]):
                # Scalar staging freezes and restores RATE around the four segment fields.
                fields.extend(stores[index + 1:index + 5])
                index += 6
            else:
                if reg == 4:
                    rates[lane] = value
                fields.append(stores[index])
                index += 1
        result[deadline] = fields
    return result


def timeline(folder):
    updates = table(folder / 'cpu-tracker-updates.tsv')
    origin = int(updates[0]['intended_edge'])
    deadlines = {int(row['intended_edge']) - origin for row in updates}
    actions = defaultdict(list)
    for row in table(folder / 'cpu-tracker-writes.tsv'):
        offset = int(row['address'], 16) - 0xf005b100
        actions[int(row['intended_edge']) - origin].append(
            (offset // 64, offset % 64 // 4, int(row['value'], 16)))
    batches = set()
    for row in table(folder / 'tracker-list-batches.tsv'):
        deadline = int(row['edge']) - origin
        if deadline in batches:
            raise SystemExit(f'Duplicate batch at relative edge {deadline}')
        batches.add(deadline)
        for text in row['stores'].split(','):
            if text.startswith('a'):
                word = int(text, 16)
                actions[deadline].append((word >> 25 & 7, word >> 22 & 7, word & 0x3fffff))
    return deadlines, batches, normalized(actions)


def main(cpu, live):
    reference, _, expected = timeline(cpu)
    scalar, batched, actual = timeline(live)
    if not batched or batched - reference or reference - (scalar | batched):
        raise SystemExit('Live playback lost, duplicated or retimed one or more logical ticks')
    if actual != expected:
        edge = next(edge for edge in sorted(actual.keys() | expected.keys())
                    if actual.get(edge) != expected.get(edge))
        raise SystemExit(f'Mismatched sample changes at relative edge {edge}: '
                         f'{expected.get(edge)} versus {actual.get(edge)}')
    print(f'{len(reference)} logical ticks, {len(batched)} batched, '
          f'{len(actual)} with matching ordered sample changes')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
