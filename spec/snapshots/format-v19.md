<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v19

**Status:** Draft. It is the snapshot side of
[ADR 0038](../../docs/adr/0038-graphics-v2-contract.md) and is written ahead of its
implementation. Items marked *ruling* were decided by the writer and are listed under
[Rulings](#rulings).

Format v19 extends [format v18](format-v18.md) with the graphics device selection of
[peripherals v14](../devices/mmio-v14.md#device-selection). A file records which graphics device
its machine carries. A **V1 file** keeps the v18 device payload byte for byte. A **V2 file**
carries the Graphics V2 state instead of the V1 engines: VRAM, TRAM, the three bank sets, the frame
and commit state and the upload window. Both carry the refresh age of
[bus memory v9](../bus/memory-v9.md#refresh) in the CPU block.

Values are unsigned little-endian words. Unused bits and words are zero. R is the RAM size in
bytes. A snapshot is taken between two edges: it holds the state after the whole tick of an edge E
and before anything of edge E + 1.

## File layout

The header is `43 33 32 53 13 00 00 00`.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | Version header |
| 8 | 4 | R |
| 12 | 4 | G, the graphics selection: 1 for the V1 device, 2 for the V2 device |
| 16 | 4 | I, TRAM_INPUT_SIZE in bytes |
| 20 | 4 | M, TRAM_MAP_SIZE in bytes |
| 24 | 4 | O, TRAM_OUTPUT_SIZE in bytes, the size of each band buffer |
| 28 | 4 | V, VRAM_SIZE in bytes |
| 32 | 48,192 | [CPU block v8](#cpu-block-v8), 6,024 u64 words |
| 48,224 | R | RAM bytes |
| 48,224 + R | 131,072 | ROM bytes |
| 179,296 + R | D | Device payload |

The selection and the four sizes are the *machine configuration* (*ruling S1*). I, M, O and V are
zero in a V1 file.

| G | Device payload | D | Total | At 16 MiB RAM |
| --- | --- | ---: | ---: | ---: |
| 1 | [Payload v10](format-v16.md#device-payload-v10), as in v18 | 40,294,272 | 40,473,568 + R | 57,250,784 |
| 2 | [Payload v11](#device-payload-v11) | 36,170,624 + I + M + 2 × O + V | 179,296 + R + D | 70,051,808 at the minimum sizes |

At the guaranteed minimum sizes (I = 65,536, M = 16,384, O = 32,768, V = 16,777,216) D is
53,095,296.

## CPU block v8

Words 0–6,015 are the [v17 CPU block](format-v17.md#cpu-block-v7), unchanged. Eight words follow
(*ruling S2*).

| Word | Value |
| --- | --- |
| 6,016 | The bus contract: 8 for [bus memory v8](../bus/memory-v8.md), 9 for [bus memory v9](../bus/memory-v9.md) |
| 6,017 | REFRESH_AGE: advancing edges since the last refresh edge |
| 6,018–6,023 | Reserved |

- The bus contract is 8 when G is 1 and 9 when G is 2. The CPU holds it because the bus unit owns
  the address map and the refresh rule, and because SYSTEM_FEATURES, which reports the V2 device in
  bit 3, is read through the CPU's control aperture.
- REFRESH_AGE is zero under contract 8, which has no refresh rule. Under contract 9 it is 0 to 114:
  a forced refresh happens by age 115 at the latest, so no stored age reaches
  `REFRESH_DEADLINE + 3`.
- Under contract 9 the bus fields hold only state reachable under bus memory v9: no latched or
  parked request carries a LOCK_WAIT reply or a certified retry, and channel word 39, the acquired
  draw surface, is zero in every channel record.

## V1 files

With G = 1 the device payload is payload v10, exactly as [v16](format-v16.md#device-payload-v10),
[v17](format-v17.md) and [v18](format-v18.md) define and validate it. No offset, word or rule
changes. General register words 25 to 29 stay reserved zero, which is what marks the payload as a
V1 payload ([below](#the-configuration-words)).

## Device payload v11

A V2 file's payload has two parts. Let A = 35,986,944, the offset of the video words in payload
v10.

### Part 1: the devices outside graphics

Bytes 0 to A − 1 keep the offsets and rules of payload v10: the raster palette, the disk and its
sector buffer, text and font RAM, the general registers, the sound registers, the sample buffer
and sound RAM. Three things differ.

- **The legacy framebuffer.** Bytes 0–307,199 held the 640 × 480 framebuffer. A V2 machine has
  none, and the bytes are zero (*ruling S3*). Keeping the range gives every later byte of part 1
  its v10 offset.
- **Interrupt registers.** General register words 22 and 23, PENDING and ENABLE, hold 11 sources:
  bit 9 is FRAME_START and bit 10 is FRAME_PUBLISHED. PENDING bit 7, BLIT, is zero, because that
  source never rises in peripherals v14. Bits 31:11 are zero. A snapshot with bit 10 set is valid
  on a V2 machine and invalid on a V1 machine.
- **The configuration words**, below.

### The configuration words

General register words 25 to 29, at payload offsets 33,872,164–33,872,183, follow RAM_SIZE in
word 24 (*ruling S4*).

| Word | V1 payload | V2 payload |
| --- | --- | --- |
| 25 | 0 | 2, the graphics selection |
| 26 | 0 | TRAM_INPUT_SIZE |
| 27 | 0 | TRAM_MAP_SIZE |
| 28 | 0 | TRAM_OUTPUT_SIZE |
| 29 | 0 | VRAM_SIZE |

Payload v10 reserves these words as zero, so every existing V1 payload already states its
selection, and the device model can tell the two layouts apart from the array alone. Words 30
and 31 stay reserved.

### Part 2: graphics

| Payload offset | Length | Contents |
| --- | ---: | --- |
| A | 256 | [Video words](#video-words), 64 words in their v10 positions |
| A + 256 | 128 | [Video extension words](#video-words), 32 words in their v10 positions |
| A + 384 | 2,048 | Scene palette: the working copy, then the copy latched at the last vertical blank |
| A + 2,432 | 1,024 | The raster palette copy the Display Copper took at the last vertical blank |
| A + 3,456 | 32,768 | Copper banks: scene 0, scene 1, display 0, display 1, 8,192 bytes each |
| A + 36,224 | 49,152 | Glyph map |
| A + 85,376 | 32,768 | Glyph RAM |
| A + 118,144 | 512 | Raster region table: 64 working words, then their display copies |
| A + 118,656 | 2,560 | Sequencer device words, 640 words as in [v16](format-v16.md#device-payload-v10) |
| A + 121,216 | 1,024 | [Graphics V2 words](#graphics-v2-words), 256 words |
| A + 122,240 | 61,440 | [Bank sets](#bank-sets): working, pending, active, 20,480 bytes each |
| A + 183,680 | I | Input TRAM |
| A + 183,680 + I | M | Map RAM |
| A + 183,680 + I + M | 2 × O | Output band buffer 0, then buffer 1 |
| A + 183,680 + I + M + 2 × O | V | VRAM |

Every section from the scene palette to the sequencer device words has the contents and rules of
its payload v10 section. Only its offset moves. The V1 memories are gone: the 1024 × 768
framebuffer, tile RAM, both maps, the sprite table, both scene buffers, graphics scratch and the
four buffered raster pages (*ruling S5*).

### Video words

The two word blocks keep the v10 numbering, so the display side reads the same word under either
selection. Words that held V1 engine state are zero.

| Block | Words kept | Meaning |
| --- | --- | --- |
| Video | 0 | RASTER |
| Video | 13–17, 18–22 | The working presentation registers, then their display copies |
| Video | 25, 26 | The frame accumulator and FRAME |
| Video | 35–37, 38–40 | The working glyph registers, then their display copies |
| Extension | 1 | The working DISPLAY_COPPER selection |
| Extension | 3, 4 | The effective display selection and its validation result |

Zero in a V2 payload: video words 1–12 (scene size, backdrop and background registers), 23 and 24
(render state and countdown), 27–34 (scene publication, sprite results and buffer sizes) and 41–63
(Blitter v2 and the queue); extension words 0, 2 and 5 (scene Copper), 6–11 (buffered rasters),
12–30 (the Blitter) and 31.

In the sequencer device words, suffix words 264–269, the Blitter queue claim, are zero: the
guarded Blitter kick does not exist in peripherals v14. The stage record keeps its v16 rules.

### Graphics V2 words

Each register word holds the value a read of that register would return.

| Word | Value |
| --- | --- |
| 0 | GFX_CONTROL: STOP in bit 0, ONCE in bit 1 |
| 1 | Frame state: 0 IDLE, 1 RUNNING, 2 COMPLETE |
| 2 | Commit state: 0 NONE, 1 VALIDATING, 2 PENDING, 3 REFUSED |
| 3 | DEFERRED, 0 or 1 |
| 4, 5 | Raster front index and scene front index, each 0 or 1 |
| 6–9 | COMMIT_SEQ, COMMIT_RESULT, COMMIT_COST, FRAME_COMMIT |
| 10–13 | FRAME_STARTED, FRAME_PUBLISHED, FRAME_COST, FRAME_REMAINING |
| 14, 15 | COMMIT_REFUSALS, UPLOAD_REFUSALS |
| 16 | Copy-window edges remaining, 0 to 5,120 |
| 17 | Release during the copy window: 1 when GRAPHICS_RELEASE was written since the COMMIT, so the commit is discarded without a result when the window ends |
| 18 | Long bank access: 1 while a working-bank access that was first presented inside a copy window is in flight. It takes two wait edges even if the window has ended |
| 19 | Reserved |
| 20–23 | The latched display bindings: raster pages 0 and 1, scene pages 0 and 1, as VRAM byte addresses |
| 24 | The latched scene size, in the SCENE_SIZE layout of the [frame descriptor](../graphics/command-list-v1.md#frame-descriptor-and-display-targets) |
| 25–31 | Reserved |
| 32, 33 | UPLOAD_DEST, UPLOAD_LENGTH |
| 34 | Upload state: 0 IDLE, 1 OPEN, 2 DRAINING |
| 35 | Result of the last OPEN, 0 to 4 |
| 36, 37 | UPLOAD_REMAINING, UPLOAD_LEVEL |
| 38, 39 | The recorded range of the current upload: first VRAM byte address and length |
| 40 | Words of the current upload already drained |
| 41 | Edges until the next drain: 0 when the FIFO is empty, otherwise 1 to `UPLOAD_DRAIN_EDGES` |
| 42–47 | Reserved |
| 48–63 | The architectural FIFO, oldest word first. Slots at or above UPLOAD_LEVEL are zero |
| 64–255 | Reserved |

**Times are stored as distances** (*ruling S6*). The payload has no absolute edge counter, so no
field holds an edge number.

- **`e_vb` and the completion edge.** A RUNNING frame completes FRAME_REMAINING edges after the
  snapshot edge, and started `FRAME_COST − FRAME_REMAINING` edges before it. `e_vb` is that edge
  and needs no word of its own. C is FRAME_COST.
- **The copy window** ends word 16 edges after the snapshot edge. The value is 5,120 after the
  tick of the COMMIT's own edge and reaches 0 in the tick that publishes the result.
- **The next drain** is word 41 edges after the snapshot edge. A later word drains
  `UPLOAD_DRAIN_EDGES` after the word before it, and a word pushed into an empty FIFO drains
  `UPLOAD_DRAIN_EDGES` after its push, so the drain edge of every word follows from this one
  distance.

**The cost of a restart** is not stored. A vertical blank that restarts the active set charges the
pre-pass cost of that set, which is a pure function of the set and the configuration. Restore
recomputes it (*ruling S7*).

### Bank sets

Each set is its list bank, 4,096 bytes, followed by its descriptor bank, 16,384 bytes. The three
sets are stored by role, not by physical copy (*ruling S8*): the hardware rotates three storages
by pointer, and which storage holds which role is not observable.

| Set | Contents |
| --- | --- |
| Working | Always the CPU's view through `F0260000–F0264FFF` |
| Pending | The set frozen by the last COMMIT while the commit state is VALIDATING or PENDING. Zero in every other commit state |
| Active | The set the command processor runs |

### VRAM, TRAM and the frame in flight

VRAM, input TRAM, map RAM and both output band buffers are stored whole. The C17 model executes a
frame atomically at its start, as [peripherals v14](../devices/mmio-v14.md#frame-model) allows, so
from the tick of `e_vb` on these memories hold the finished frame. A snapshot of a RUNNING frame
therefore holds its results already, with FRAME_REMAINING edges left before they may be published
(*ruling S9*). The front indices and latched bindings still describe the previous picture until
publication, so the composed frame of a restored machine is unchanged.

## Restore

Restore validates the whole file before it replaces any live state. A rejected snapshot changes
nothing.

**The configuration.**

- G is 1 or 2 and equals the machine's selection. **A snapshot is refused by a machine with the
  other selection.**
- With G = 1, I, M, O and V are zero.
- With G = 2, each of I, M, O and V is a power of two inside the range
  [peripherals v14](../devices/mmio-v14.md#machine-parameters) gives it, and each equals the
  machine's size. **A snapshot is refused by a machine whose TRAM or VRAM sizes differ.**
- R is a valid RAM size, equals general register word 24 and is the machine's RAM size, as in
  [v11](format-v11.md#restore).
- The file's length is the total its configuration gives.
- General register words 25 to 29 equal G, I, M, O and V in a V2 payload and are zero in a V1
  payload. The bus contract in the CPU block matches G.

**A V1 file** then passes the v18 checks unchanged, with REFRESH_AGE zero.

**A V2 file** passes the v18 checks for part 1, the v10 rules of each kept section, and these:

- The legacy framebuffer bytes, the retired video and extension words and every reserved word are
  zero. A stored presentation, glyph, region or DISPLAY_COPPER value that a bus write would refuse
  is refused.
- **Frame.** GFX_CONTROL has only bits 1:0. The frame state is 0 to 2. FRAME_REMAINING is 1 to
  FRAME_COST while RUNNING and 0 otherwise. `FRAME_STARTED − FRAME_PUBLISHED`, modulo 2^32, is 0
  while IDLE and 1 otherwise. Both front indices and DEFERRED are 0 or 1.
- **Sets.** The active set passes the [pre-pass](../graphics/command-list-v1.md#validation). While
  a frame is RUNNING or COMPLETE, FRAME_COST equals the active set's pre-pass cost. FRAME_COST is
  otherwise that cost or 0.
- **Commit.** The copy-window distance is 1 to 5,120 exactly when the commit state is VALIDATING,
  and word 17 is zero in every other state. With PENDING, the pending set passes the
  pre-pass, COMMIT_RESULT is 0 and COMMIT_COST is its cost. With REFUSED, COMMIT_RESULT holds a
  code from 1 to 9. The pending set is zero in the states NONE and REFUSED.
- **Long bank access.** Word 18 is set only when the CPU block holds a latched READ or WRITE to
  `F0260000–F0264FFF` that the CPU owns and that has waited 1 or 2 edges: the access was presented
  at least once, inside a copy window, and completes after its second wait edge. A request that
  has not been presented yet, or one a sequencer channel owns, cannot have set the word. The word
  may outlive the copy window by the rest of that access.
- **Bindings.** The four latched page addresses are multiples of 4, each page lies inside VRAM,
  and the scene size is 1–640 by 1–480.
- **Upload.** The state is 0 to 2 and the result 0 to 4. In the state IDLE the level and word 41
  are zero. In OPEN and DRAINING the recorded range is a multiple of 4 in address and length, is
  not empty and lies inside VRAM. With `pushed = (length − UPLOAD_REMAINING) / 4`,
  UPLOAD_REMAINING is a multiple of 4 no greater than the length, word 40 is at most `pushed`, and
  UPLOAD_LEVEL is `pushed −` word 40 and at most `UPLOAD_FIFO_WORDS`. OPEN has UPLOAD_REMAINING
  above zero. DRAINING has a level above zero. Word 41 is nonzero exactly when the level is.
- **Locks.** While the frame state is RUNNING or COMPLETE, the recorded range of an unfinished
  upload touches no page of the active set's
  [reference mask](../devices/mmio-v14-upload.md#vram-pages-and-reference-masks). Such an upload
  could not have been opened.
- **Free contents.** The working set, VRAM and TRAM accept every byte value. A working set that
  would not validate is legal: it is refused only when committed.
- **Cross-checks.** The CPU block and payload are validated together, as in
  [v16](format-v16.md#restore): the owner of the physical request, the stage record against the
  video state, and every sequencer channel's next beat, which may name only an endpoint that
  exists under the file's selection.

**Older files.** A V1 machine accepts v12 through v18 under their original rules. The reader
places their bytes after the 32-byte v19 header fields with G = 1 and zero sizes, and appends the
eight new CPU words with contract 8 and zero REFRESH_AGE. A V2 machine refuses every file older
than v19: those files hold V1 graphics state, which has no V2 equivalent, and no conversion is
defined (*ruling S10*). Restore rejects every other container version.

## Exact replay

A snapshot taken between any two edges restores to an identical continuation: the same bus
replies, interrupts, register reads and composed frames on the same edges. That holds in each of
these states, which the layout above covers:

- inside a copy window, at any distance from its end, including after a GRAPHICS_RELEASE;
- with a bank access in flight that was decided inside the window;
- with a frame RUNNING at any distance from its completion edge, or COMPLETE and waiting for a
  vertical blank, with or without a commit PENDING behind it;
- with a start DEFERRED by an unfinished upload;
- with an upload OPEN or DRAINING, any FIFO level and any distance to the next drain, and with a
  push held by the FIFO-full wait;
- on any REFRESH_AGE, including the edge before a forced refresh.

**What a snapshot never holds.** The guest clock-enable stall is physical. A stalled machine has
simply not reached its next advancing edge, so no state is "in a stall", and the C17 model never
stalls. Stall counts, VRAM latency, scanout underflow, the physical upload buffer's depth and the
refresh edges issued while the clock is held are host-side or physical and are not stored. Nor
are host profiling, window state or the host's idle and refresh counters.

## Rulings

| Ruling | Decision |
| --- | --- |
| S1 | The selection and the TRAM and VRAM sizes are recorded in the file header, after R, so a reader can size and refuse a file before reading its payload |
| S2 | The CPU block grows by eight words for both selections. It holds the bus contract and REFRESH_AGE, because the bus unit owns the map and the refresh rule |
| S3 | A V2 payload keeps the legacy framebuffer's byte range, zeroed, so that every device outside graphics keeps its v10 offset |
| S4 | General register words 25 to 29 hold the selection and sizes. Zero means V1, so a v18 payload is a valid V1 payload unchanged |
| S5 | The V2 payload drops the V1 memories and zeroes the V1 engine words. The display-side sections keep their v10 contents at new offsets |
| S6 | `e_vb`, the copy-window end and the next drain are stored as distances from the snapshot edge, not as edge numbers |
| S7 | The cost of restarting the active set is recomputed at restore and not stored |
| S8 | Bank sets are stored by role. A pending set that is not live is stored as zero |
| S9 | VRAM and TRAM hold the model's atomic result of a frame from its start edge |
| S10 | A V2 machine refuses v18 and older files. A V1 machine keeps accepting v12 to v18 |
| S11 | Two pieces of state that the drafts imply but do not name are stored: the release-during-window bit and the long-bank-access bit |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
