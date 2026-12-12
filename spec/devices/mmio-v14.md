<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v14: Graphics V2

**Status:** Draft. It specifies the device side of
[ADR 0038](../../docs/adr/0038-graphics-v2-contract.md) and is written ahead of its implementation.
Items marked *ruling* were decided by the writer and are listed under [Rulings](#rulings).

Peripherals v14 replaces the scene engine, the Blitter registers and the buffered rasters of
[v4](mmio-v4.md) to [v12](mmio-v12.md) with the Graphics V2 device. Every device outside graphics
keeps its [v13](mmio-v13.md) contract. [Bus memory v9](../bus/memory-v9.md) gives the address map.
This document has three companions:

- the [upload window](mmio-v14-upload.md), the only path from RAM to VRAM;
- the [command-list ISA](../graphics/command-list-v1.md), which defines the banks' contents, list
  validation and the frame cost C;
- the [pixel-processor ISA](../graphics/pixel-processor-v1.md).

All numbers are unsigned 32-bit little-endian words unless stated otherwise. Offsets are
hexadecimal. "The tick" is the video tick of an advancing edge, which runs after that edge's bus
transaction and CPU step, as in every earlier version.

## Device selection

Until the cut-over in [ADR 0038 §7](../../docs/adr/0038-graphics-v2-contract.md#7-software-owner),
a machine configuration selects exactly one graphics device:

| Configuration | Bus | Peripherals | Graphics device |
| --- | --- | --- | --- |
| **V1** | [Bus memory v8](../bus/memory-v8.md) | [Peripherals v13](mmio-v13.md) | The V1 scene engine, Blitter and buffered rasters |
| **V2** | [Bus memory v9](../bus/memory-v9.md) | Peripherals v14, this document | The Graphics V2 device |

- **The selection is fixed for the life of a machine.** It is chosen when the machine is created and is recorded in snapshots. A snapshot is refused by a machine with the other selection.
- **Both devices are never present together,** because their address maps overlap.
- **Every device outside graphics** behaves identically under both selections.
- **Detection.** Bit 3 of [SYSTEM_FEATURES](mmio-v12-system.md) is 1 on a V2 machine and 0 on a V1 machine (*ruling R10*). libgfx reads it when a session opens and binds its V1 or V2 driver.
- **At the cut-over** the V1 selection is removed, and this document's contract becomes the only one.

## Machine parameters

Four read-only registers report the sizes of the graphics memories, as `RAM_SIZE` reports RAM
([v6](mmio-v6.md)). The values are fixed for the life of a machine. Reset sets them from the board,
and a snapshot records them.

| Register | Guaranteed minimum | Rule (*ruling R1*) |
| --- | ---: | --- |
| `TRAM_INPUT_SIZE` | 65,536 | Bytes of input TRAM. A power of two from 64 KiB to 1 MiB, in 4 equal banks |
| `TRAM_MAP_SIZE` | 16,384 | Bytes of map RAM. A power of two from 16 KiB to 256 KiB |
| `TRAM_OUTPUT_SIZE` | 32,768 | Bytes of **each** of the two output band buffers. A power of two from 32 KiB to 256 KiB |
| `VRAM_SIZE` | 16,777,216 | Bytes of VRAM. A power of two from 16 MiB to 256 MiB |

A program written for the minimum runs on every machine. The C17 model is configured with the
sizes of the machine it models.

## Register page

The Graphics V2 registers occupy `F005C300–F005C3FF`, which v11 left unmapped (*ruling R2*). They
take aligned full-word accesses in the peripheral window, with two-edge timing. Offsets are
relative to `F005C000`. An offset without an entry is unmapped and returns ERROR in both profiles.

| Offset | Register | Access | Reset | Meaning |
| --- | --- | --- | --- | --- |
| `300` | GFX_VERSION | R | 2 | Graphics contract version |
| `304` | GFX_CONTROL | R/W | 1 | Bit 0 STOP. Bit 1 ONCE. Bits 31:2 reserved, written as zero |
| `308` | GFX_STATUS | R | 0 | See [Status](#status) |
| `30C` | COMMIT | W | — | Write 1 to commit the working banks |
| `310` | COMMIT_SEQ | R | 0 | Accepted commits since reset, modulo 2^32 |
| `314` | COMMIT_RESULT | R | 0 | Result of the last validated commit: code in bits 7:0, list word index in bits 25:16 |
| `318` | COMMIT_COST | R | 0 | Frame cost C of the last commit that validated, in edges |
| `31C` | FRAME_COMMIT | R | 0 | The COMMIT_SEQ value of the active set |
| `320` | FRAME_STARTED | R | 0 | Frames started since reset, modulo 2^32 |
| `324` | FRAME_PUBLISHED | R | 0 | Frames published since reset, modulo 2^32 |
| `328` | FRAME_COST | R | 0 | Cost C of the frame in flight, or of the last one started |
| `32C` | FRAME_REMAINING | R | 0 | Edges until the frame in flight completes, or 0 |
| `330` | COMMIT_REFUSALS | R | 0 | Commits refused by validation, modulo 2^32 |
| `334` | UPLOAD_REFUSALS | R | 0 | Upload opens refused, modulo 2^32 |
| `340–354` | Upload registers | — | — | See the [upload window](mmio-v14-upload.md#registers) |
| `360` | TRAM_INPUT_SIZE | R | board | See [Machine parameters](#machine-parameters) |
| `364` | TRAM_MAP_SIZE | R | board | |
| `368` | TRAM_OUTPUT_SIZE | R | board | |
| `36C` | VRAM_SIZE | R | board | |

`FRAME` at offset `008` keeps its v4 meaning: vertical blanks since reset.

### Status

| GFX_STATUS bits | Field |
| --- | --- |
| 1:0 | Frame state: 0 IDLE, 1 RUNNING, 2 COMPLETE |
| 5:4 | Commit state: 0 NONE, 1 VALIDATING, 2 PENDING, 3 REFUSED |
| 8 | DEFERRED: the last vertical blank that could have started a frame did not, because of an unfinished upload |
| 12 | Raster front index, 0 or 1 |
| 13 | Scene front index, 0 or 1 |
| Others | Reserved, read zero |

The machine is *stopped* when STOP is set and the frame state is IDLE.

### Refusals

Under the native v5.1 profile these rows extend the [v7 refusal table](mmio-v7.md). The legacy
profile observes ERROR on each.

| Condition | Reason |
| --- | --- |
| Any register in the page accessed with a proper partial lane mask | Width |
| A write to a read-only register, or a read of COMMIT | Direction |
| GFX_CONTROL write with any of bits 31:2 set | Value |
| COMMIT write of a value other than 1 | Value |
| COMMIT write while the commit state is VALIDATING | Busy |

A refused access changes nothing. Upload refusals are in the
[upload document](mmio-v14-upload.md#refusals).

## Bank rotation and commit

The command-list bank (1,024 words) and the descriptor bank (256 slots of 16 words) exist in three
copies each. A *set* is one list bank with one descriptor bank.

| Copy | Who uses it | Mutability |
| --- | --- | --- |
| Working | The CPU, through `F0260000–F0264FFF` | Read and write at any time |
| Pending | Nobody. It waits for a vertical blank | Frozen from its COMMIT |
| Active | The command processor | Frozen while it is active |

The copies rotate by pointer. The CPU can never reach the pending or active copy, so a half-edited
list is never latched.

**COMMIT.** An accepted write of 1 to COMMIT on edge E, in the bus transaction of E:

1. increments COMMIT_SEQ;
2. discards any earlier pending set that has not been activated;
3. makes the working set's contents, as they are after every bus write before E, the new pending
   set;
4. sets the commit state to VALIDATING and opens the *copy window*, edges E + 1 to
   E + `BANK_COPY_EDGES` inclusive.

The working copy's contents do not change. The CPU goes on editing the same data, so edits are
incremental.

**The copy window** (*ruling R3*). `BANK_COPY_EDGES` is 5,120: one word of the 20,480-byte set per
edge. During the window the hardware refreshes its new working storage from the pending set and
runs the validation pre-pass. Three things are guest-visible:

- **The fixed wait.** An access to either working bank whose first presented edge lies in the
  window takes two wait edges instead of one: four edges from issue to ready, the ROM's timing.
  The decision is made on that first presented edge and does not change if the window ends during
  the access. The access reads or writes the working copy normally and is never refused.
- **COMMIT is refused** with Busy.
- **An upload OPEN is refused** with result 2 ([upload](mmio-v14-upload.md#open)).

**The end of the window.** In the tick of edge E + `BANK_COPY_EDGES`, before any vertical-blank
step of that tick, validation publishes its result:

- **Valid.** The commit state becomes PENDING, COMMIT_RESULT becomes 0 and COMMIT_COST becomes the
  frame cost C. Validation and C are pure functions of the pending set and the
  [machine parameters](#machine-parameters), as the
  [command-list ISA](../graphics/command-list-v1.md#validation) defines.
- **Refused.** The commit state becomes REFUSED, COMMIT_RESULT takes the code and the word index
  of the offending command, and COMMIT_REFUSALS increments. The pending set is discarded. The
  active set and COMMIT_COST are unchanged, so the last valid list keeps running.

A commit therefore *takes effect* at the end of its window (*ruling R4*). A vertical blank inside
the window does not activate it. A vertical blank on edge E + `BANK_COPY_EDGES` can.

**Activation.** A starting vertical blank with the commit state PENDING makes the pending set
active, sets FRAME_COMMIT to that commit's COMMIT_SEQ value and returns the commit state to NONE.
The previous active set is discarded. With any other commit state the active set is unchanged.

At reset all three copies of both banks are zero. A zero list bank is a valid list: its first word
is `END`.

## Frame model

A frame is one execution of the active list. The model executes it atomically at its start. The
hardware executes it progressively. The results agree because the active set is frozen, every
memory the list touches is closed to uploads, and no CPU address reaches VRAM or TRAM.

### Per-edge steps

The tick of every advancing edge E runs these steps in order, after the existing timer, disk and
sound ticks.

1. **Upload drain.** A word whose drain edge is E is written to VRAM
   ([upload](mmio-v14-upload.md#drain)).
2. **Completion.** If the frame state is RUNNING and E is the frame's completion edge
   `e_vb + C`, the state becomes COMPLETE and FRAME_REMAINING becomes 0. Otherwise a RUNNING frame
   has `FRAME_REMAINING = e_vb + C − E`.
3. **Commit window end**, as above.

### Vertical-blank steps

When E is a vertical-blank edge, the tick continues with these steps. The vertical-blank schedule
is that of [v4](mmio-v4.md): 60 per 16,000,000 edges.

4. **Display latch.** The presentation registers, both palettes, the glyph registers, the region
   table and an armed sequencer stage are latched as in v12. The Display Copper bank selection is
   latched here too, **unless the frame state is RUNNING** (*ruling R5*).
5. **Publication.** If the frame state is COMPLETE:
   - for each display pair whose flip bit is set in the active frame descriptor, the front index
     toggles;
   - the display bindings are latched from the active frame descriptor
     ([display targets](../graphics/command-list-v1.md#frame-descriptor-and-display-targets));
   - FRAME_PUBLISHED increments, the frame state becomes IDLE and interrupt source 10 is raised.
6. **Start.** If the frame state is IDLE and STOP is clear:
   - let S be the pending set if the commit state is PENDING, otherwise the active set;
   - if S references a VRAM page of an unfinished upload, DEFERRED is set and nothing else happens
     in this step ([visibility](mmio-v14-upload.md#visibility));
   - otherwise DEFERRED clears, a pending S is activated, the frame starts with `e_vb = E`, the
     frame state becomes RUNNING, FRAME_COST and FRAME_REMAINING become C, FRAME_STARTED increments
     and interrupt source 9 is raised. If ONCE is set, STOP is then set.
7. **FRAME and interrupt source 6** update as in v4.

**Consequences.**

- One vertical blank can publish frame n and start frame n + 1. A vertical blank that falls while
  a frame is RUNNING publishes nothing and starts nothing, and only FRAME advances.
- No vertical blank is a completion deadline. A frame whose cost is 2.5 intervals starts at
  vertical blank 0, completes during interval 2, and is published at vertical blank 3, which also
  starts the next frame.
- A frame whose completion edge is a vertical-blank edge is published on that edge, because step 2
  precedes step 5.
- Without a new commit the same active list runs again. Every frame start, repeated or new, raises
  source 9 (*ruling R6*). Software compares FRAME_COMMIT with the COMMIT_SEQ it recorded to learn
  that its commit was latched.
- Partial frames are never visible. A list draws to the back page of a display pair, and only
  publication exchanges the pages.

### Same-edge rules

The bus transaction of an edge precedes its tick.

| On vertical-blank edge E, the bus transaction of E… | Effect on the tick of E |
| --- | --- |
| clears STOP | A frame can start on E |
| sets STOP | No frame starts on E. A COMPLETE frame is still published on E, and interrupt source 10 still rises |
| sets or clears ONCE | The start of E uses the new value |
| writes COMMIT | Nothing: the copy window has just opened, so this commit cannot be activated on E |
| writes a working bank | Nothing: neither the pending nor the active set changes |
| writes a Display Copper select | The selection latched in step 4 of E is the new one |
| pushes the last word of an upload | The upload is unfinished on E, since that word drains later |

A commit whose window ends on vertical-blank edge E is activated on E, because step 3 precedes
step 6. An upload whose last word drains on E is finished on E, because step 1 precedes step 6.

### Stopping

- **STOP** ends restarts. A frame in flight is not cancelled: it completes on its completion edge
  and is published at the following vertical blank. The machine is then stopped. Software waits
  for frame state IDLE before a mode change or before lending the screen.
- **ONCE** makes the next start set STOP, so a list runs exactly once. This serves work that must
  not repeat, such as an XOR blit (*ruling R7*).
- **While stopped**, the active set holds no upload locks, and the vertical-blank display latch
  runs on every vertical blank, so the display side behaves as in v12.
- **GRAPHICS_RELEASE** (offset `0B0`), in the bus transaction that writes it, also sets STOP,
  clears ONCE, discards a PENDING or REFUSED commit and aborts an open upload. During a copy
  window the commit is discarded when the window ends, without a result. A frame in flight still
  completes and is published.

### Interrupts

Interrupt source 9, FRAME_START, is set in step 6 of the tick that starts a frame (*ruling R6*).
Interrupt source 10, FRAME_PUBLISHED, is set in step 5 of the tick that publishes a frame
(*ruling R11*). PENDING, ENABLE and ACK widen to 11 bits, so `IRQ_MASK` becomes `7FF`. Sources 0
to 8 keep their rules. Source 7, BLIT, never rises in v14. Guest headers name the new bits
`CONS32_IRQ_FRAME_START` (`0x200`) and `CONS32_IRQ_FRAME_PUBLISHED` (`0x400`).

- **Every publication raises source 10**: one with no flip bit set, one of a frame that was in
  flight when STOP or GRAPHICS_RELEASE was written, and one of a restart of the same list.
  Nothing else raises it. Source 10 and FRAME_PUBLISHED change in the same tick, so after any
  tick the number of rises equals the increments of FRAME_PUBLISHED.
- **Order in a tick.** On a vertical-blank edge E that publishes frame n and starts frame
  n + 1, PENDING gains bit 10 in step 5, bit 9 in step 6 and bit 6 in step 7, all in the tick
  of E. An interrupt handler that runs after E sees all three.
- **Meaning for software.** At a publication the pending commit, if any, starts in the same
  tick, unless STOP is set or an unfinished upload defers it. So after source 10 the pending
  slot is free and the device accepts the next commit. A commit still in its copy window on
  the publishing edge is not pending yet: it is not started on that edge, and the slot is
  not free until it has started. With ONCE the device is then stopped
  and holds no upload lock unless that start happened.
- **Sticky, like every source.** PENDING bit 10 stays set until a 1 is written to ACK bit 10.
  It latches whether or not ENABLE bit 10 is set.
- **Same-edge rule.** The bus transaction of E precedes the tick of E. An ACK of bit 10
  written on E clears a rise from an earlier edge, and a publication on E then sets the bit
  again, so no rise is lost. An ENABLE write on E applies to the tick of E.
- **Reset** clears PENDING and ENABLE bit 10 with the rest.

This version exposes frame start, through source 9 and FRAME_STARTED, and publication, through
source 10 and FRAME_PUBLISHED. There is no mid-frame signal. Source 6 still marks every vertical
blank.

## V1 registers

The display side of the video device is unchanged. The V1 engines are replaced by command lists,
and their registers are retired (*ruling R8*). A retired offset is unmapped and returns ERROR in
both profiles.

| Offsets | Registers | v14 |
| --- | --- | --- |
| `008`, `010` | FRAME, RASTER | Kept |
| `080–090` | Presentation registers | Kept |
| `09C`, `0A0` | DISPLAY_COPPER and its status | Kept. The latch moves as step 4 states |
| `0B0` | GRAPHICS_RELEASE | Kept, with the effects under [Stopping](#stopping) |
| `0F0–0F8` | Glyph registers | Kept |
| `200–2FF` | Raster regions | Kept |
| `000`, `004`, `00C`, `014–024`, `040–07C` | Scene STATUS, SUBMIT, PUBLISHED, SCENE_SIZE, BACKDROP, sprite results and background registers | Retired. `DRAW`, `DRAWD` and uniforms replace them |
| `094`, `098` | SCENE_COPPER and its status | Retired. `ROWTAB` replaces the scene Copper. Its two banks stay mapped as plain memory |
| `0A4–0AC`, `0B4`, `0B8` | Buffered raster control, flip and flip counts | Retired. Publication replaces the flip |
| `0C0–0EC`, `100–110` | Blitter and queue registers | Retired. Transfer commands replace them |

**Composition.** `cons32_video_compose` stays the reference for the composed picture. Its steps are
those of v4, v10 and v11, with two changed sources:

- the raster index of pixel `(x, y)` is the VRAM byte at `raster_front + W × y + x`, where W is
  640 or 1,024 by RASTER and `raster_front` is the displayed raster page;
- the scene pixel is the VRAM byte at `scene_front + 640 × y + x`, with the scene size recorded at
  publication.

The text plane, the key, the clip, the regions, the glyph plane and the Display Copper are
unchanged.

**Sequencer.** A GRAPHICS channel of [v12](mmio-v12.md#command-lists-and-authority) keeps these
endpoints: the inactive Display Copper bank, the glyph map and glyph RAM, the stage alias and
`DISPLAY_COPPER`. The tile, map, sprite, raster and scratch endpoints, `SCENE_COPPER`, scene
`SUBMIT` and the guarded Blitter kick no longer exist, and a list that names one fails as for any
unlisted target. The working banks and the upload window are not sequencer endpoints in this
version. WAIT mode 3, Blitter idle, is always true.

## Determinism

Every guest-visible event in this document is a pure function of guest state, the committed sets
and the edge count. The physical state of VRAM traffic never appears in a register. Stall counts,
memory latency and scanout underflow exist on the host debug path only. When physical work is not
finished at its architectural edge, the
[guest clock-enable stall](../graphics/command-list-v1.md#the-guest-clock-enable-stall) holds the
guest clock until it is.

## Reset and device state

Reset sets GFX_CONTROL to 1, clears every counter and status field, zeroes the three copies of
both banks, empties the upload FIFO and zeroes VRAM and TRAM. Both front indices become 0. The
display bindings become raster pages at VRAM `00000000` and `000C0000` and scene pages at
`00180000` and `001CB000`, with scene size 640 × 480. A reset machine shows a black raster until
its first publication. The text plane needs no VRAM and works at once.

Snapshot contents are left to snapshot format v19.

## Rulings

| Ruling | Decision |
| --- | --- |
| R1 | Each TRAM region and VRAM is a power of two in size, with the stated upper limits. `VRAM_SIZE` is reported beside the three TRAM sizes, with a minimum of 16 MiB |
| R2 | The registers sit at `F005C300–F005C3FF` with the offsets in the table |
| R3 | `BANK_COPY_EDGES` is 5,120. The modelled wait is one extra wait edge on working-bank accesses during the window, which equals ROM timing and keeps the bus service proof. COMMIT and OPEN are refused during the window |
| R4 | Validation runs at COMMIT, inside the copy window, and not at the starting vertical blank. A refused commit is never activated and the previous list keeps running. A commit takes effect when its window ends |
| R5 | While a frame is RUNNING, the Display Copper selection is not latched, so the list that goes live is the one selected when the frame is published. Every other display latch stays on every vertical blank |
| R6 | The start interrupt is source 9 and rises at every frame start, including a restart of the same list |
| R7 | GFX_CONTROL has a ONCE bit beside STOP |
| R8 | The V1 scene, Blitter, queue and buffered-raster registers are retired from the V2 guest map. Until the cut-over, the V1 device remains available as the other machine selection, behind libgfx's V1 driver, and serves as the differential oracle |
| R9 | Reset display bindings and the zero-filled VRAM and TRAM are as stated under [Reset](#reset-and-device-state) |
| R10 | SYSTEM_FEATURES bit 3 reports the V2 device. The machine selection is fixed per machine and recorded in snapshots |
| R11 | The publication interrupt is source 10 and rises at every publication, in step 5, before the start of step 6 (owner, 2026-12-11) |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
