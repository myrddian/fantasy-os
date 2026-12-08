<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0032 · The sequencer: command lists that run in the CPU's free bus clocks

**Status.** V1 decisions are recorded in the amendment below. Sections before the amendment
preserve the original proposal for context. The amendment and its linked specifications
take precedence.

## Context

The bus-idle counters (`docs/research/bus-idle-2026-11-29.md`) measured that about 14–17 % of all clock edges have nothing on the bus. That holds in the Robo-Soccer duel, the 1024 × 768 panel and the Lisp REPL path, and is about 38,000–46,000 edges per 60 fps frame of 266,666. About 4,700–7,400 three-edge slots a frame lie in runs of 3 or more. That is too little for bulk video, which stays with the Blitter and MOVER ([ADR 0029](0029-fast-block-operations.md), [ADR 0031](0031-blitter-v2.md)). It is ample for steady, low-bandwidth work:

| Work | Per frame |
| --- | --- |
| 16-bit stereo audio at 44.1 kHz | 735 words |
| One disk sector | 128 words |
| A row of glyph cells | 128 words |
| Palette, region or Copper updates | Tens of words |

Today the CPU does all of this itself, on a deadline:
- it feeds sound through the SRAM port;
- it changes synth registers on time;
- it copies disk sectors;
- it times screen updates to the vertical blank.

Every deadline steals CPU time from the program and turns a slow frame into a glitch.

The Copper already shows the pattern for video registers: a list of timed writes that the hardware runs, so the CPU doesn't have to be there at the right moment. The sequencer applies that pattern to the whole system, using the clocks the CPU leaves free.

## Decision

### 1. The bus-free signal and priority

- **Free edges.** The CPU's bus unit raises BUS_FREE on an edge where it has no transaction latched and its microword needs no transaction. This is the "empty" class of the bus-idle counters.
- **Who takes a free edge.** The sequencer may start one transaction on a free edge. A new transaction takes the normal access time: 3 edges for RAM or the graphics window, 2 for the peripheral window.
- **Collisions.** The bus unit decides edge by edge with no lookahead. If the CPU needs the bus while a sequencer transaction is in flight, the CPU waits until that transaction ends, which is at most 2 edges (*ruling*).
- **Order between requesters.** Instruction prefetch keeps priority over normal sequencer work. A sequencer channel in urgency (§4) goes ahead of prefetch. A critical channel goes ahead of the CPU's own next transaction.

### 2. The engine

The sequencer has 4 channels in fixed priority order, channel 0 highest. Each runs a **command list** in RAM, like a Copper list but for any device.

**The command words.** Each command is two words:

| Command | Effect |
| --- | --- |
| `MOVE reg, value` | Writes a device register |
| `WAIT until` | Waits for a condition: an edge count, a sound-frame count, the next vertical blank, a raster row, Blitter idle, or a stream level |
| `COPY src, dst, n` | Copies n words from RAM to device memory, or the reverse, in free slots |
| `STREAM ring` | Keeps a device FIFO topped up from a RAM ring (§3) |
| `SIGNAL n` | Raises sequencer interrupt bit n and sets a flag the CPU can read |
| `LOOP n, target` | Repeats a span n times |
| `JUMP target` | Continues at another address |
| `END` | Stops the channel |

**What the sequencer is not.** It has no arithmetic and no branches on data, apart from LOOP counts and WAIT conditions. It is a sequencer, not a second CPU, so it stays small and deterministic.

**Where commands may write (*ruling*).** MOVE and COPY may target an allowed set of destinations:
- sound registers and the SRAM port;
- the video registers' working copies (latched at vertical blank, so updates are tear-free);
- the glyph map and glyph RAM;
- the region table;
- the Copper banks;
- the Blitter argument and queue registers, so a list can start a queue;
- the disk registers.

Writes to RAM go only through COPY into a declared buffer. CPU and kernel structures are never targets, and any other target stops the channel with an error status.

**Fetching commands.** The engine reads each command in free slots at 3 edges per word, so the CPU fetches nothing on the sequencer's behalf.

### 3. Streams

A STREAM command binds a channel to a RAM ring: base, length, a read pointer the engine advances, and a write pointer the program advances. The first sinks are:

| Sink | What the engine does |
| --- | --- |
| **The sound stream voice** | A new 16-bit stereo PCM voice in the sound device that plays at exactly 44.1 kHz from a FIFO of 256 words in block RAM, mixed with the existing voices and channels. The engine refills the FIFO from the ring |
| **Disk read** (version 2, *ruling*) | Multi-sector reads straight into a RAM ring, one interrupt per batch |

The ring is a power of two in length (*ruling*: the wrap is a mask). A stream raises its SIGNAL when the ring drops below half full, so the producer refills it at its own pace.

### 4. Deadlines and urgency

- **Urgency.** A WAIT that has matured, or a stream below its low-water mark, puts its channel into urgency until the next WAIT, or until the stream climbs back above the mark.
- **Critical.** A stream FIFO below its critical mark makes its channel critical.
- **The guarantee.** A matured MOVE lands within a stated, bounded jitter of its WAIT condition. Audio never underruns while the ring holds data. Both hold even in a tight CPU loop that leaves no free edges, at a cost of at most 3 edges of CPU stall per word in that case.

### 5. What it lets the system do

These are the ways to use the free time the owner asked about:

1. **Sound without the CPU on a deadline.**
   - **Streaming PCM**, through the stream voice.
   - **A hardware tracker:** a list of `WAIT sound-frame t` / `MOVE voice register` commands plays notes, envelopes and effects on exact sample times. A Lisp synth editor builds the list, and the CPU leaves it alone while it plays.
2. **Frames prepared early and fired on time.**
   - During a frame, the program builds the next frame's changes in RAM: glyph cell rows, a new region table, palette fades, Copper lists, Blitter queue descriptors.
   - A channel waits for the vertical blank, then COPYs them into place and starts the Blitter queue.
   - The CPU never has to be awake at the vertical blank, and every update lands in the same frame.
3. **Background preparation.**
   - Upload sprite or tile data, glyph sets and sample data into device memory over many frames, in free slots, ahead of when a scene needs it.
   - Read disk ahead in version 2.
4. **Timed events for the CPU.** `WAIT` then `SIGNAL` makes a sample-accurate or row-accurate interrupt, with no timer reprogramming.

### 6. Software

- **The kernel** owns the 4 channels.
  - `SeqOpen(list, priority)` gives a task a channel, and `SeqClose` gives it back.
  - Task end and graphics-ownership changes stop the task's channels, as they do the Blitter queue.
  - Sequencer interrupts wake waiters, as `BlitWait` does.
- **Libraries.** LIBSND gains `snd_stream_*` and a tracker-list builder. LIBGFX gains `gfx_seq_*` for frame updates timed to the vertical blank.
- **Lisp** bindings come through the device catalogue.
- **Program code stays high-level:** programs build lists with library calls and never write engine registers.

### 7. FPGA cost

| Part | Cost |
| --- | --- |
| BUS_FREE | One wire out of the bus unit |
| Priority multiplexer | In the bus unit: sequencer, then prefetch, with urgency and critical overrides |
| Sequencer | 4 sets of channel registers, a command decoder and one bus-master path. No new memory port |
| Stream voice FIFO | About 1 KB of block RAM |
| Allowed-target check | An address range comparator |

### 8. Versions, determinism and measurement

- **Determinism.** Every decision follows from bus-unit and sequencer state on that edge, so replay and snapshots stay exact.
- **Versions.** The specs are peripherals v12 and bus memory v8. Snapshot format v16 and C/Odin ABI 19 add the channel state and the stream FIFO.
- **Measurement, never asserted in tests.** Extend the bus-idle benches to report:
  - stream underruns, and the words served from free edges against urgency and critical steals;
  - the CPU slowdown measured back to back.

  Run them for streaming audio during the duel, a tight ALU loop and MOVEW-heavy code.

## Consequences

- **Deadline work leaves the CPU.** Audio, synth timing and frame-synchronised updates move to lists, so the CPU's time becomes flexible and a slow frame no longer glitches sound or tears the screen.
- **The CPU pays a small, bounded cost:** at most 2 edges per collision normally, and 3 per word in critical cases. Measurements will show the real figure.
- **One more bus requester.** The bus unit becomes a small arbiter, which ADR 0017's "the CPU is the sole bus master" must be amended to allow.

## Open items

- One edge of lookahead in the bus unit, to remove the 2-edge collision stall.
- Disk read streams in version 2.
- Whether MOVE should also target the CPU's interrupt controller, for software interrupts. This version uses SIGNAL instead.
- A cap per channel on COPY bursts, so a long COPY can't hold back a lower-priority stream.

## Amendment 1 · V1 implementation contract

The owner chose to put the four-channel list engine inside the CPU bus unit. Its
requests share the physical latch that serves own access, stack fill and spill, and
prefetch. The CPU remains the sole external bus master under [ADR 0017](0017-copper-blitter.md).
The bus unit arbitrates without lookahead. Graphics operand locking retains CPU logical
wait behavior while a certified no-effect attempt can yield the one physical latch.

- [Bus memory v8](../../spec/bus/memory-v8.md) defines ownership, the lock retry and the
  12-edge service bound. Timed writes reserve one peripheral access. Their eligible
  issue edges must be at least 16 edges apart. CPU use of the latch and all transactions
  already presented are accounted for. The proof applies only after the relevant action
  is armed or the stream is bound with committed data.
- [Peripherals v12](../../spec/devices/mmio-v12.md) defines the list encodings, authority,
  PCM ingress, IRQ and vertical-blank publication. A completed 328-word bank of presentation
  and glyph control, regions and scene palette can publish at a requested blank. The full
  bank must be armed at least one edge before that blank. Uploads to live glyph and legacy
  palette memory have no atomic update guarantee. Existing Copper and Blitter publication
  rules still apply. Raster-row waits, raw sample SRAM cursor writes and disk access are
  deferred. Coherent declared RAM sinks are supported in v1.
- [Kernel ABI v7](../../spec/abi/kernel-v7.md) appends the guest interfaces and records
  buffer and resource lifetimes. [C/Odin ABI 19](../../spec/abi/c-odin-v19.md) and
  [snapshot v16](../../spec/snapshots/format-v16.md) publish together with the feature.
- Deadline edges, latches and no-effect rejection are behavior to test. Idle-bus capacity,
  stalls across a workload and desktop real-time rate are measurements to report.

V2 disk transfers remain a separate deliverable.

## Amendment 2 · Timed native sample updates

[Timed sample batches](../../spec/devices/mmio-v12-sample.md) extend SOUND lists with
an independent sample-lane claim. The CPU bus unit fetches each ordered packet through
the ordinary latch. A packet prepared ahead of its deadline commits locally at the
exact edge before the mixer. This operation uses neither a second bus access on the
commit edge nor a synth reservation. LIBSND uses it for live MOD tick effects under
the kernel sound claim. The public MOD transport selects the scalar backend when the
operation is unavailable or unsuitable. [Design and delivery graph](../superpowers/specs/2026-11-30-timed-sample-tracker.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
