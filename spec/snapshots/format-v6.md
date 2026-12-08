<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v6

Format v6 extends [v5](format-v5.md) with the [peripherals v3](../devices/mmio-v3.md) device payload. Restore rejects other container versions. A snapshot is taken after both CPU and device ticks at an edge boundary. Sound replays identically given identical later bus accesses, audio drains and host events at the same edges.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 06 00 00 00` |
| 8 | 44,416 | CPU block v3, 5,552 little-endian u64 words, with [v5 semantics](format-v5.md#cpu-block-v3) |
| 44,424 | 16,777,216 | RAM bytes |
| 16,821,640 | 131,072 | ROM bytes |
| 16,952,712 | 10,821,120 | Device payload v3 |

Total size is 27,773,832 bytes. Before the next edge the machine recomputes the CPU IRQ input from the restored devices. Host resources such as the SDL output queue and monitor WAV file are outside the snapshot.

## Device payload v3

| Payload offset | Length | Contents |
| --- | --- | --- |
| 0 | 307,200 | Framebuffer |
| 307,200 | 1,024 | Palette |
| 308,224 | 512 | Sector buffer |
| 308,736 | 8,388,608 | Block medium |
| 8,697,344 | 4,800 | Text RAM |
| 8,702,144 | 4,096 | Font RAM |
| 8,706,240 | 256 | General device registers, 64 little-endian u32 words |
| 8,706,496 | 1,088 | Sound state, 272 little-endian u32 words |
| 8,707,584 | 16,384 | PCM ring, little-endian signed i16 left then right in each frame |
| 8,723,968 | 2,097,152 | Sample RAM in ascending byte order |

The general register words 0–15, 19–23 and 32–63 retain their v5 meanings. Former audio words 16–18 and reserved words 24–31 must be zero. IRQ PENDING and ENABLE now allow `00–3F`.

### Sound words

| Global word index | Field |
| --- | --- |
| 0 | SRAM_ADDR |
| 1 | MASTER_VOLUME |
| 2 | STATUS |
| 3–5 | FILTER_CUTOFF, FILTER_RESONANCE, FILTER_MODE |
| 6 | Frame accumulator |
| 7–8 | Ring head and count in frames |
| 9–10 | Filter low and band, signed two's-complement |
| 11–15 | Reserved, zero |
| 16–143 | Eight channel blocks, 16 words each |
| 144–271 | Eight voice blocks, 16 words each |

| Word in channel block | Field |
| --- | --- |
| 0–3 | Active START, LENGTH, LOOP_START, LOOP_LENGTH |
| 4–7 | Pending START, LENGTH, LOOP_START, LOOP_LENGTH |
| 8–12 | RATE, VOLUME, PAN, CONTROL, POSITION |
| 13 | Position fraction |
| 14 | Pending flag, 0 or 1 |
| 15 | Reserved, zero |

| Word in voice block | Field |
| --- | --- |
| 0–9 | FREQ, PULSE_WIDTH, CONTROL, ATTACK_DECAY, SUSTAIN_RELEASE, VOLUME, PAN, ROUTE, ENV, OSC |
| 10 | 24-bit phase |
| 11 | Nonzero 23-bit noise LFSR |
| 12 | Envelope stage, 0 release, 1 attack, 2 decay, 3 sustain |
| 13 | Elapsed frames in the envelope step |
| 14–15 | Reserved, zero |

### Restore validation

The host validates the size, header and device payload before replacing CPU or memory. CPU validation uses the v5 block rules. General device validation retains the v5 timer, FIFO, mailbox, disk and text checks, with the revised IRQ and reserved word ranges above.

Sound validation requires every register to fit its range in [peripherals v3](../devices/mmio-v3.md), the frame accumulator below 16,000,000, ring head below 4,096 and count at most 4,096. Low and band must each be between −1,048,576 and 1,048,576 inclusive. Channel fractions fit 16 bits and integer positions are at most `200000`. A playing channel must have a valid active sample set and its position must be below the playable end. A pending flag of 1 requires play set. When the flag is zero, the active and pending copies must match. The pending copy may represent an in-progress sequence of guest register writes, so restore checks its individual fields. The same applies to sample sets staged while stopped. The engine checks combined sample bounds when it tries to latch those values.

Each voice's phase, LFSR, stage and envelope counter must satisfy the ranges and step periods above. Release requires gate clear, and attack, decay and sustain require gate set. Attack level is below 255. Decay level is above the sustain target except when just entering decay at full level with a zero counter. In sustain the level is at most the sustain target. In sustain and in release at level zero, the counter is zero. Otherwise it must be below the current step period. All reserved words must be zero. Every byte pattern is valid PCM and sample RAM data.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
