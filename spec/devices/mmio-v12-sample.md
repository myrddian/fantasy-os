<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Timed sample-channel batches

This extends [peripherals v12](mmio-v12.md). SYSTEM_FEATURES bit 2 indicates support.
For SOUND authority, bits 23:16 optionally select native sample lanes 7:0. A nonzero
sample mask requires zero synth mask, DESC and DATA extents, and owns only the timed
sample-list grammar below. Overlapping sample masks conflict during live jobs.
Sample ownership is independent of synth ownership and PCM ingress.

| Pair | Words |
| --- | --- |
| WAIT by advancing edge | `20000005`, absolute low edge word |
| WAIT by mixed sample | `20000006`, absolute sound sample counter |
| SAMPLE_BATCH | `90000000 OR count`, zero |
| Literal stores | `ceil(count / 2)` pairs of packed words, with zero padding in the second word for odd counts |
| END | zero, zero |

The count ranges from zero through 128. `A0000000 OR lane << 25 OR reg << 22 OR value`
is a sample-channel write. `reg` is the word index, START through CONTROL, and `value`
is 22 bits. `B0000000 OR lane << 25` clears only that lane's sample STATUS bit. Values,
ordered writes and resulting segments follow [the native sample rules](mmio-v3.md).
Neither literal form is executable outside the payload. An empty batch has no literals.

The channel loads and statically validates the full packet before admission using ordinary
RAM grants. Use the existing modulo-2³² forward half-range rules. The packet must be armed
on an earlier advancing edge than its target. The exact local commit happens after the
ordinary physical bus phase and before MIX. Mode 5 affects the first mix on or after the
selected edge. Mode 6 affects the specified sample. The packet is validated as an ordered
native transition before the commit. Invalid or missed packets are terminal and effect no
changes. Preceding committed packets remain visible. A completed job STOP on the target
edge suppresses the packet. An armed packet due on the final advancing HALT edge can commit.

An accepted commit advances PC past its WAIT, header, and payload. PROGRESS increments once
for each committed batch and retains that count through terminal status. Per-batch IRQ is
unnecessary. Ordinary terminal notification and inspection fields carry through. There is
no second transfer latch, bus master, or timed-reservation exclusion with synth moves.
Snapshots preserve packet preparation and admission state.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
