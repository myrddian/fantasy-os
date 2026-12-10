<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v14: the upload window

**Status:** Draft. It is part of [peripherals v14](mmio-v14.md) and specifies §4 of
[ADR 0038](../../docs/adr/0038-graphics-v2-contract.md). Items marked *ruling* were decided by the
writer and are listed under [Rulings](#rulings).

The upload window is the only path from RAM to VRAM. The CPU stays the only bus master: it writes
words into a block-RAM FIFO inside the graphics device, and the device drains the FIFO into VRAM
through its own port. One upload is open at a time. It names a destination range in VRAM, and the
words pushed fill that range in ascending order.

Block stores reach about 6.25 MB/s, so uploads suit assets and damaged rectangles. Work that can
stay inside VRAM uses the transfer commands of the
[command-list ISA](../graphics/command-list-v1.md#transfers).

## Registers

Offsets are relative to `F005C000`, in the Graphics V2 page. Access rules are those of the
[page](mmio-v14.md#register-page).

| Offset | Register | Access | Reset | Meaning |
| --- | --- | --- | --- | --- |
| `340` | UPLOAD_DEST | R/W | 0 | VRAM byte address of the first byte. Every value is accepted and is checked at OPEN |
| `344` | UPLOAD_LENGTH | R/W | 0 | Length in bytes. Every value is accepted and is checked at OPEN |
| `348` | UPLOAD_CONTROL | W | — | 1 OPEN, 2 ABORT |
| `34C` | UPLOAD_STATUS | R | 0 | State in bits 1:0: 0 IDLE, 1 OPEN, 2 DRAINING. Result of the last OPEN in bits 7:4. Other bits read zero |
| `350` | UPLOAD_REMAINING | R | 0 | Bytes of the current upload not yet pushed |
| `354` | UPLOAD_LEVEL | R | 0 | Words in the architectural FIFO, 0 to `UPLOAD_FIFO_WORDS` |

UPLOAD_DEST and UPLOAD_LENGTH are plain storage. An accepted OPEN copies them, so a later write
affects only the next upload.

**Constants** (*ruling U1*, provisional until the board is measured):

| Constant | Value | Meaning |
| --- | ---: | --- |
| `UPLOAD_DRAIN_EDGES` | 2 | Edges between two drained words: 32 MB/s |
| `UPLOAD_FIFO_WORDS` | 16 | Depth of the architectural FIFO |
| `UPLOAD_PAGE_BYTES` | 65,536 | Granularity of the lock test |

## VRAM pages and reference masks

VRAM is divided into pages of `UPLOAD_PAGE_BYTES`. Lock tests work on whole pages (*ruling U2*).

The *reference mask* of a set is the set of pages touched by any of these in its descriptor bank:

- each page of a valid display pair in the frame descriptor, slot 0;
- the byte extent of each valid surface descriptor in slots 1 to 31 whose space is VRAM and that
  has no display role. A surface with a role lies inside a page of its pair, which is already in
  the mask, and its BASE is a page offset rather than a VRAM address.

The [command-list ISA](../graphics/command-list-v1.md#descriptors) defines both layouts and the
extent. The mask is a pure function of the descriptor bank. It does not depend on which
descriptors the list uses, so it is conservative and needs no list walk. Every VRAM operand of
every command is a surface descriptor, so the mask covers every byte a list can read or write.

- **The pending mask** is the mask of the pending set while the commit state is PENDING. It is
  empty otherwise.
- **The active mask** is the mask of the active set while the machine is not
  [stopped](mmio-v14.md#status). It is empty while stopped.

## Open

A write of 1 to UPLOAD_CONTROL always returns READY and reports a result in UPLOAD_STATUS bits
7:4, as a V1 `BLIT_START` did. The tests run in this order, in the bus transaction of the write:

| Result | Meaning |
| --- | --- |
| 1 | An upload is OPEN or DRAINING |
| 2 | The commit state is VALIDATING, so the pending mask is not settled |
| 3 | Bad range: UPLOAD_DEST or UPLOAD_LENGTH is not a multiple of 4, the length is zero, or the range passes `VRAM_SIZE` |
| 4 | Locked: the range touches a page of the pending mask or of the active mask |
| 0 | Accepted |

- **A refusal is immediate.** Results 1 to 4 change nothing except the result field and increment
  UPLOAD_REFUSALS. The device never waits for a lock to clear. Software uploads into a spare
  region and switches descriptors at its next commit.
- **Acceptance** sets the state to OPEN and UPLOAD_REMAINING to the length, and records the
  destination range.

A write of any other value to UPLOAD_CONTROL, except 2, is refused as shown under
[Refusals](#refusals).

## Push

A push is an aligned full-word write to any address in `F0270000–F027FFFF`. The address within the
window is ignored (*ruling U3*). The window has one wait edge, like the rest of the
[graphics block-RAM window](../bus/memory-v9.md#graphics-block-ram-window).

The write is resolved on its first presented edge with a wait count of at least one, against the
state left by the previous edge's tick:

1. If the state is not OPEN, the write is refused as shown under [Refusals](#refusals) and
   changes nothing.
2. If UPLOAD_LEVEL equals `UPLOAD_FIFO_WORDS`, the reply is not ready and the write is resolved
   again on the next edge. This is the FIFO-full wait.
3. Otherwise the word enters the FIFO, UPLOAD_LEVEL increments and UPLOAD_REMAINING decreases by
   4. When UPLOAD_REMAINING reaches 0, the state becomes DRAINING and no further push is accepted.

**The FIFO-full wait is deterministic.** A nonempty FIFO drains one word every
`UPLOAD_DRAIN_EDGES` edges, so a full FIFO has room within two edges and the wait adds at most
one wait edge. That keeps the access inside ROM timing and inside the bus service proof. With the
v1 constants the wait cannot occur at all: the bus delivers at most one push every two edges,
which is the drain rate, so UPLOAD_LEVEL never exceeds 2. The rule is stated so that a change of
constant, or a later sequencer destination, has defined behaviour.

Word n of an upload, counted from 0, holds bytes `4n` to `4n + 3` of the range in little-endian
order.

## Drain

Each pushed word has a *drain edge*. With `p(n)` the edge on which word n was pushed and `d(n)` its
drain edge:

```text
d(0) = p(0) + UPLOAD_DRAIN_EDGES
d(n) = max(p(n), d(n − 1)) + UPLOAD_DRAIN_EDGES
```

In step 1 of the tick of edge `d(n)`, word n is written to VRAM at `dest + 4n`, it leaves the
FIFO, and UPLOAD_LEVEL decrements. The drain sequence restarts with each upload.

**Completion.** The *drain-completion edge* of an upload is the drain edge of its last word. In
that tick, after the write, the state becomes IDLE. The upload is *unfinished* from its accepted
OPEN until then.

**The physical buffer** is deeper than the architectural FIFO, to absorb DDR3 stalls. If the
physical drain falls behind, the
[guest clock-enable stall](../graphics/command-list-v1.md#the-guest-clock-enable-stall) holds the
guest clock at a push that the physical buffer cannot take, and at a drain-completion edge that
the physical drain has not reached. Neither is guest-visible.

## Abort

A write of 2 to UPLOAD_CONTROL ends an OPEN upload early. Words already pushed still drain to
their addresses, and words already drained stay in VRAM. UPLOAD_REMAINING keeps its value, and the
state becomes DRAINING, or IDLE at once when the FIFO is empty. ABORT in any other state is
accepted with no effect. [GRAPHICS_RELEASE](mmio-v14.md#stopping) performs the same abort.

## Visibility

Uploaded bytes are visible to a frame when both of these hold:

- the frame starts at or after the upload's drain-completion edge;
- the frame runs a set from a COMMIT whose descriptors reference the bytes.

The device enforces the first condition instead of trusting software (*ruling U4*). An upload can
be open only where no live set references it, but a later COMMIT may reference its destination
while it is still unfinished. Step 6 of the [vertical-blank steps](mmio-v14.md#vertical-blank-steps)
therefore tests the set S it is about to start. If the reference mask of S touches a page of an
unfinished upload's recorded range, the vertical blank activates nothing and starts nothing, and
sets DEFERRED. The start is tried again at every later vertical blank. The drain-completion edge
is architectural, so the vertical blank that finally starts the frame is exact.

An upload that software leaves OPEN defers such a start until it is completed or aborted.

**Same-edge cases.**

| Case | Outcome |
| --- | --- |
| The last word drains on vertical-blank edge E | The upload is finished on E. Drain is step 1, start is step 6 |
| The last word is pushed on vertical-blank edge E | The upload is unfinished on E |
| OPEN on the edge a commit's copy window ends | Result 2: the bus transaction precedes the tick that ends the window |
| OPEN on a vertical-blank edge that publishes the last frame of a machine with STOP set | Tested against the active mask, since the machine is not yet stopped in the bus transaction |
| OPEN on the edge after that | The active mask is empty |
| COMMIT on the edge of an accepted OPEN | Impossible: one bus transaction per edge |

## Refusals

Under the native v5.1 profile these rows extend the [v7 refusal table](mmio-v7.md). The legacy
profile observes ERROR on each.

| Condition | Reason |
| --- | --- |
| An upload register accessed with a proper partial lane mask | Width |
| A write to UPLOAD_STATUS, UPLOAD_REMAINING or UPLOAD_LEVEL, or a read of UPLOAD_CONTROL | Direction |
| UPLOAD_CONTROL write of a value other than 1 or 2 | Value |
| A read of the upload window | Direction |
| A window write with a proper partial lane mask | Width |
| A window write while the state is not OPEN | Sealed |

A refused OPEN is not a bus refusal: it returns READY and reports its result in UPLOAD_STATUS.

## Reset

Reset clears the registers, empties the FIFO and sets the state to IDLE.

## Rulings

| Ruling | Decision |
| --- | --- |
| U1 | The drain rate is one word every 2 edges. The architectural FIFO holds 16 words. Both are provisional |
| U2 | Locks are tested on 64 KiB pages, and a set's references are taken from its descriptor bank alone: the frame descriptor and the VRAM surfaces in slots 1 to 31. The test is conservative and takes one edge |
| U3 | An upload is a linear byte range with word pushes. Lengths are multiples of 4, and the window ignores its address bits. There is no rectangle form: software uploads packed rows and places them with a `COPY` |
| U4 | A frame start that would read an unfinished upload is deferred to a later vertical blank instead of being refused or left to software |
| U5 | OPEN reports a result and always returns READY. Upload completion is polled and raises no interrupt |
| U6 | ABORT keeps the words already pushed |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
