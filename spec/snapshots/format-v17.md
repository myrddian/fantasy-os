<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v17

Format v17 extends [format v16](format-v16.md) with the CPU sequencer's partial and
completed timed sample batch payloads. The header is `43 33 32 53 11 00 00 00`.
R is the installed RAM size in bytes. Values use little-endian order.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | Version header |
| 8 | 4 | R |
| 12 | 48,128 | CPU block v7, 6,016 u64 words |
| 48,140 | R | RAM bytes |
| 48,140 + R | 131,072 | ROM bytes |
| 179,212 + R | 40,294,272 | Unchanged device payload v10 |

The total is 40,473,484 + R bytes, or 57,250,700 at 16 MiB.

## CPU block v7

The first 5,760 words retain their layout. Within each 48-slot list channel record,
configuration word 6 admits the sample-lane mask, phase word 20 admits 15 (sample
payload fetch) and 16 (sample batch armed), and formerly reserved word 43 gives
the number of fetched u32 words. That count includes the zero padding word for
an odd-length batch, once fetched.

Words 5,760–6,015 contain four consecutive 64-slot buffers, one per channel.
At slot i, the low and high u32 halves store payload words 2i and 2i + 1.
All unfetched words are zero, including the whole buffer outside the new phases.
Restore checks each saved word against the list's lane mask and field limits,
the inline packet bounds and padding, the cursor and physical latch, and a
future target in the forward half range. An armed job has finished fetching
the packet, and a fetching job has more words to read. For a sample-counter
target the full-machine restore also checks the stored device counter.

Restore continues to accept formats v12 through v16. A v16 image reads its
original shorter CPU block and untouched device payload. Active v16 jobs could
use neither sample-lane authority nor sample phases. Inactive configuration
preserves the aperture's ordinary readback of unvalidated authority bits.
The sample-read slot remains reserved and added buffers restore as zero.
Older supported images keep their existing conversions.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
