<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v16

Format v16 adds the CPU sequencer of [ADR 0032](../../docs/adr/0032-sequencer.md).
R is the installed RAM size in bytes. The header is `43 33 32 53 10 00 00 00`.
Values are unsigned little-endian words and unused bits and words are zero.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | Version header |
| 8 | 4 | R |
| 12 | 46,080 | CPU block v6, 5,760 u64 words |
| 46,092 | R | RAM bytes |
| 46,092 + R | 131,072 | ROM bytes |
| 177,164 + R | 40,294,272 | Device payload v10 |

The total is 40,471,436 + R bytes, 57,248,652 at 16 MiB.

## CPU block v6

Words 0–5,551 are the [v15 CPU block](format-v15.md). Its bus fields carry
the ordinary CPU request or the parked logical CPU request, zero when neither
is present. The tail records whether that logical request is parked and, if a
sequencer request is also latched, the actual external request. Their state
must be reachable under [bus v8](../bus/memory-v8.md). If the CPU bus fields
are nonzero and not parked, that CPU request owns the sole physical latch.
Suffix word numbers are relative to CPU word 5,552. Fields are u32 within
their u64 slot unless noted.

| Word | Value |
| --- | --- |
| 0 | Bit 0 logical CPU request parked, bit 1 cooldown valid, other bits zero |
| 1–2 | Normal arbitration channel 0..3, grants used 0..7 |
| 3–5 | Timed channel plus one, its generation, eligible edge (u64) |
| 6 | Last admitted timed eligible edge (u64) if cooldown valid |
| 7–12 | Latched sequencer command, address, write data, lane mask, waited, phase |
| 13–14 | Latched sequencer channel plus one, its generation |
| 15 | Bound STREAM channel plus one |

Use zero to represent no channel and clear its associated fields. A sequencer
bus phase is its channel's in-flight microphase below. Command is 1 read or
2 write. Only lanes 15 are valid for a sequencer request. A parked CPU request
requires a sequencer-owned physical latch and a saved CPU endpoint and wait
phase eligible for the lock certificate. Terminal frozen transactions retain
their exact owner and continuation. If HALT or FAULT cancels a CPU-side
prefetch, apply ordinary CPU zeroing only to the CPU fields.

Four channel records of 48 u64 slots follow, first at suffix word 16. Their
format is as follows. Retain configuration and generation for inactive channels,
with per-run results retained until START. Values required for each phase remain
valid, and spare slots or unused pieces of staging are zero.

| Channel word | Value |
| --- | --- |
| 0–8 | Configuration words in aperture order LIST_BASE through GRAPHICS_BYTES |
| 9–15 | Generation, public state, error, events, PC, progress, error address |
| 16–19 | Current pair words 0/1 and WAIT lookahead pair words 0/1 |
| 20 | Microphase |
| 21–25 | Descriptor fetch count and up to four descriptor words in order |
| 26 | One COPY read word if pending write |
| 27 | Flags, defined below |
| 28–29 | LOOP pair index and remaining branches |
| 30–31 | WAIT mode and operand |
| 32–38 | PCM address, capacity, head, tail, final limit, previous occupancy sample, reserved slot flag |
| 39 | Acquired physical draw-surface ID, or zero |
| 40 | Terminal intent for DRAINING: 0 DONE, 1 CANCELLED, 2 ERROR |
| 41–47 | Reserved |

Microphases 0..13, respectively, are inactive, first pair read, second pair read,
decode, first adjacent pair read, second adjacent pair read, WAIT armed,
descriptor fetch, COPY read, COPY write, PCM RAM read, timed MOVE, display
publication wait, and dependent queue drain. An opcode's ordinary MOVE bus
phase uses decode. Flags bits 0..6 are valid current word 0, valid current word 1,
valid adjacent word 0, valid adjacent word 1, eligible urgent action, sealed PCM,
and active glyph upload claim. All higher bits are zero. A read may be next, physically in flight or
complete at the captured edge if the corresponding phase and progression fields
agree. Staged words that have not been read yet are zero.

## Device payload v10

The payload begins with all 40,291,712 bytes of [payload v9](format-v15.md).
IRQ pending/enable words allow bit 8. The addition consists of 640 u32 words at
byte offset 40,291,712. Stage values and logical copies use the layout from
[peripherals v12](../devices/mmio-v12.md#vertical-blank-publication). Legacy visible
and working storage retain their old offsets.

| Suffix word | Value |
| --- | --- |
| 0–3 | Wrapping sound sample count, PCM FIFO read slot, occupancy, saturating underrun count |
| 4–259 | 256 packed FIFO words, empty slots zero |
| 260–263 | Stage channel plus one, generation, target FRAME, armed bit |
| 264–269 | Queue channel plus one, generation, scratch base, scratch bytes, descriptors admitted, orphan-drain bit |
| 270–280 | Stage coverage bitmap, word i bit j covers stage word 32i+j |
| 281–283 | Reserved |
| 284–611 | 328 stage words |
| 612–639 | Reserved |

A released stage clears its record, coverage and scratch values. An unarmed
stage has target zero. Blank publishes no stale values after restore. An
orphan-draining queue lacks a channel after program replacement, retains its
bounded scratch claim while an entry finishes, and raises no old-generation
sequencer event. The v11 native queue status still behaves normally.

## Restore

Readers accept v12–v16. Apply the existing v12 through v15 conversion rules
before zero-extending with the new CPU and device suffixes. Earlier bit 8 is
reserved zero. For a v16 candidate validate sizes, field widths, unused words,
both component payloads, and all CPU/device relationships before replacing
live state. Verify the rightful owner and generation of the physical request,
stream, FIFO, stage and queue, the representable next phase and endpoint, and
all active ranges and pointer arithmetic. Validate new stage/queue claim
against video state. For an admitted range verify the next beat can only refer
to a defined endpoint, then revalidate the live target on actual use. A busy
lock or sealed page can be represented without making an illegal access.
On failure leave all live bytes and observations unchanged. Snapshots exclude
host profiling, window state and host-side output buffering. Guest IRQ waiters,
buffer ownership and pin lifetimes travel in RAM with the running guest kernel.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
