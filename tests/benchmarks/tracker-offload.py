# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

import argparse
from collections import Counter, defaultdict
import csv
from fractions import Fraction
import json
from math import ceil
from pathlib import Path
import sys


SAMPLE_BASE = 0xf005b100
STRIDE = 64
FAMILY = ('start', 'length', 'loop_start', 'loop_length', 'rate', 'volume', 'pan', 'control')
TUNING = {'rate', 'volume', 'pan'}
POSITION = ('order', 'row', 'tick', 'pass', 'speed', 'bpm')
HEADER = ('update', *POSITION, 'intended_edge', 'first_update_edge', 'writes',
          'after_repeat_tuning', 'channel_count', 'first_ready', 'last_ready',
          'ready_span_edges', 'first_sample_before', 'last_sample_before', 'families')


def table(path):
    with path.open() as stream:
        return list(csv.DictReader(stream, delimiter='\t'))


def register(address):
    if SAMPLE_BASE <= address < SAMPLE_BASE + 8 * STRIDE:
        lane, offset = divmod(address - SAMPLE_BASE, STRIDE)
        if offset % 4 == 0 and offset // 4 < len(FAMILY):
            return lane, FAMILY[offset // 4]
    raise ValueError(f'unexpected sound register {address:08x}')


def grouped_writes(records, updates):
    by_update = defaultdict(list)
    last_tuning = {}
    previous_edge = previous_sample = 0
    outside = 0
    for record in records:
        address, value = (int(record[key], 16) for key in ('address', 'value'))
        edge, sample = (int(record[key]) for key in ('ready_edge', 'sample_before'))
        if edge <= previous_edge or sample < previous_sample or int(record['source']) != 1:
            raise ValueError(f'unordered or non-CPU trace at {edge}')
        previous_edge, previous_sample = edge, sample
        lane, kind = register(address)
        repeated = kind in TUNING and last_tuning.get(address) == value
        if kind in TUNING:
            last_tuning[address] = value
        identifier = record['update']
        deadline = int(record['intended_edge'])
        if deadline == 0:
            outside += 1
            continue
        if identifier not in updates or deadline != int(updates[identifier]['intended_edge']):
            raise ValueError(f'mismatched deadline for update {identifier}')
        by_update[identifier].append((edge, sample, kind, lane, repeated))
    return by_update, outside


def score_updates(updates, itinerary):
    if not updates or (itinerary is not None and len(updates) != len(itinerary)):
        raise ValueError('trace/score service count mismatch')
    origin = int(updates[0]['intended_edge'])
    score_time = Fraction(0)
    result = {}
    previous_service = 0
    for index, update in enumerate(updates, start=1):
        identifier = str(index)
        if update['update'] != identifier:
            raise ValueError(f'non-sequential update ID at update {identifier}')
        deadline, began = (int(update[key]) for key in ('intended_edge', 'first_observed_edge'))
        if not previous_service < deadline <= began:
            raise ValueError(f'deadline/order mismatch at update {identifier}')
        previous_service = began
        expected = update
        if itinerary is not None:
            expected = itinerary[index - 1]
            next_score_time = score_time + Fraction(40_000_000, int(expected['bpm']))
            if expected['update'] != identifier or abs(origin + ceil(score_time) - deadline) > 1:
                raise ValueError(f'expected score deadline mismatch at update {identifier}')
            if began >= origin + ceil(next_score_time) - 1:
                raise ValueError(f'late service at update {identifier}')
            if any(key in update and update[key] != expected[key] for key in POSITION):
                raise ValueError(f'expected score position mismatch at update {identifier}')
            score_time = next_score_time
        result[identifier] = update | {field: expected.get(field, '-') for field in POSITION}
    return result


def describe(updates, writes):
    by_update, outside = grouped_writes(writes, updates)
    stats = Counter(total_updates=len(updates), writes_outside_updates=outside)
    stats.update(dict.fromkeys(('zero_writes', 'one_write', 'multiple_writes',
                                'zero_after_repeat', 'one_after_repeat', 'multiple_after_repeat'), 0))
    physical, remaining = Counter(), Counter()
    rows = []
    for identifier, update in updates.items():
        deadline, began = (int(update[key]) for key in ('intended_edge', 'first_observed_edge'))
        commits = by_update[identifier]
        total = len(commits)
        after_repeat = sum(not row[4] for row in commits)
        counts = Counter(row[2] for row in commits)
        physical.update(counts)
        remaining.update(row[2] for row in commits if not row[4])
        stats['within_updates'] += total
        stats['repeated_tuning'] += total - after_repeat
        stats['zero_writes' if total == 0 else 'one_write' if total == 1 else 'multiple_writes'] += 1
        stats['zero_after_repeat' if after_repeat == 0 else
              'one_after_repeat' if after_repeat == 1 else 'multiple_after_repeat'] += 1
        lanes = len({row[3] for row in commits})
        stats['multiple_channels'] += lanes > 1
        stats['peak_writes'] = max(stats['peak_writes'], total)
        stats['peak_remaining'] = max(stats['peak_remaining'], after_repeat)
        first_edge = last_edge = first_sample = last_sample = span = '-'
        if commits:
            first_edge, first_sample, *_ = commits[0]
            last_edge, last_sample, *_ = commits[-1]
            if first_edge <= began:
                raise ValueError(f'write precedes entry into update {identifier}')
            span = last_edge - first_edge
            stats['peak_span_edges'] = max(stats['peak_span_edges'], span)
            stats['multiple_sample_counts'] += first_sample != last_sample
        rows.append((identifier, *(update[field] for field in POSITION), deadline, began,
                     total, after_repeat, lanes,
                     first_edge, last_edge, span, first_sample, last_sample,
                     ','.join(f'{kind}={count}' for kind, count in sorted(counts.items())) or '-'))
    return rows, {'totals': dict(stats), 'physical_families': dict(physical),
                  'after_repeat_families': dict(remaining)}


def main():
    parser = argparse.ArgumentParser(description='Classify the native MOD tracker register trace')
    parser.add_argument('updates', type=Path)
    parser.add_argument('writes', type=Path)
    parser.add_argument('--itinerary', type=Path)
    parser.add_argument('--summary', type=Path)
    args = parser.parse_args()
    itinerary = table(args.itinerary) if args.itinerary else None
    updates = score_updates(table(args.updates), itinerary)
    rows, summary = describe(updates, table(args.writes))
    output = csv.writer(sys.stdout, delimiter='\t', lineterminator='\n')
    output.writerow(HEADER)
    output.writerows(rows)
    if args.summary:
        args.summary.write_text(json.dumps(summary, indent=2, sort_keys=True) + '\n')


if __name__ == '__main__':
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
