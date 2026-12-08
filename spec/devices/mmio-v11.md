<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v11

Peripherals v11 extends [v10](mmio-v10.md) with Blitter v2 ([ADR 0031](../../docs/adr/0031-blitter-v2.md)): a second video register page and destination logic modes. The expand operation (START 4), the line operation (START 5), the descriptor queue, the [raster regions](#raster-regions) and the [display Copper targets](#display-copper-targets) for the glyph plane and the regions are defined below. Everything else keeps its v10 contract, including every v5 Blitter rule that this document does not change.

## The register page

The video registers grow into `F005C100–F005C1FF`, because `F005C000–F005C0FF` is full. The page takes aligned full-word accesses and follows the access rules of the [v4 video registers](mmio-v4.md). The page at `F005C200–F005C2FF` holds the [raster regions](#raster-regions). Every offset in `100–1FF` without an entry below is unmapped and returns ERROR in both profiles, as is `F005C300` and everything above it.

| Offset | Name | Access | Reset | Meaning |
| --- | --- | --- | --- | --- |
| `100` | BLIT_MODE | R/W | 0 | See below |
| `104` | BLIT_END_XY | R/W | 0 | Line end point: signed X in bits 15:0 and signed Y in bits 31:16. Every value is accepted |
| `108` | BLIT_QUEUE | R/W | 0 | Scratch address of the first [queue](#queue) descriptor. A write starts the queue |
| `10C` | BLIT_QUEUE_CONTROL | R/W | 0 | Bit 0: the next accepted BLIT_QUEUE write waits for the next vertical blank. The bit is one-shot: it clears when that queue starts waiting (ruling B-R19). Bits 31:1 are reserved, written as zero |
| `110` | BLIT_QUEUE_STATUS | R | 0 | See [Queue status](#queue-status) |

A read of BLIT_MODE or BLIT_END_XY returns the value last written, a read of BLIT_QUEUE_CONTROL the value last written unless a queue has since cleared bit 0, and a read of BLIT_QUEUE returns the address of the last queue that was accepted. The [Blitter](mmio-v5.md#blitter) reads BLIT_MODE and BLIT_END_XY at START and keeps what it needs with the admitted operation, so a write while a blit runs affects only the next START.

## BLIT_MODE

| Bits | Field |
| --- | --- |
| 1:0 | Destination logic: 0 replace, 1 XOR, 2 AND, 3 OR |
| 7:2 | Reserved, written as zero |
| 15:8 | Expansion background colour, used by [expand](#expand) |
| 16 | Expansion background transparent, used by [expand](#expand) |
| 31:17 | Reserved, written as zero |

A write with any reserved bit set changes nothing and is refused as shown under [Refusals](#refusals).

## Logic modes

**The stage.** Every byte a blit writes passes through the logic stage together with the byte already in the destination. This covers the bytes of copy, of fill and of colour-key copy that are written, which excludes those that the key skips. With old byte `d` and incoming byte `s`:

| Mode | Written byte |
| --- | --- |
| 0 replace | `s` |
| 1 XOR | `d ^ s` |
| 2 AND | `d & s` |
| 3 OR | `d \| s` |

Fill's incoming byte is BLIT_COLOR. Colour-key copy tests the incoming byte against BLIT_COLOR before the stage, as in v5.

**Overlap.** The v5 ordering rule for one surface decides which bytes are processed first, so the result is as if every source byte were read from the pre-START source and every destination byte from the pre-START destination. For a copy within one surface, each destination byte is therefore `d ^ s` with both taken before the blit. XOR applied twice with the same copy restores the destination when the source and destination rectangles are disjoint, and it does not in general when they intersect.

**Replace.** Mode 0 is the v5 behaviour exactly, in pixels and in BLIT_EDGES. Bits 15:8 and 16 never change a copy, fill or key copy.

**Timing.** A mode other than replace reads each destination transfer before it writes it, so the transfer rule of [v5](mmio-v5.md#admission-and-timing) counts every destination transfer twice and a source transfer once. With `T` the total:

```text
BLIT_EDGES = 32 + 8 × H + 2 × T
```

For example, a 64 × 64 copy from scratch with stride 64 into a draw page has 2,048 transfers per operand. In replace mode `T` is 4,096 and BLIT_EDGES is 8,736. In XOR mode `T` is 6,144 and BLIT_EDGES is 12,832. A 64 × 64 fill has 2,048 destination transfers, so BLIT_EDGES is 4,640 in replace mode and 8,736 in XOR mode. Colour-key copy counts every destination transfer, skipped bytes included, as in v5.

The longest blit is now a full 1024 × 768 copy or colour-key copy in a logic mode, at most 2,365,472 edges (32 + 8 × 768 + 2 × 3 × 393,216). A full-page fill in a logic mode is at most 1,579,040 edges (32 + 8 × 768 + 2 × 2 × 393,216). The v10 interrupt latency bound grows with it, and software that must bound the latency splits a blit into bands.

## Expand

START 4 turns a 1-bit source into 8-bit pixels. The Blitter accepts START values 1–5, and a write of 0 or of 6 or more is refused as before.

**Operands.** The source must be a raw operand: tile RAM, either map or scratch. A framebuffer source, a direct framebuffer, or any surface outside the Blitter's operand set gives result 3. The destination follows the v5 rules, including clipping to a framebuffer destination. BLIT_SIZE gives the width `W` in pixels and the height `H` in rows. BLIT_SRC_XY must be zero and BLIT_SRC_STRIDE is in bytes and must be at least `ceil(W / 8)`, else result 4. The requested source is `ceil(W / 8)` bytes wide.

**Pixels.** Source bit 7 of each byte is the leftmost pixel, as in [Font RAM](mmio-v2.md#text-mode), and bit 0 the rightmost. Pixel `(u, v)` of the clipped rectangle reads bit `7 - ((s + u) & 7)` of source byte `v × stride + ((s + u) >> 3)` from the retained source start, where `s` is defined under Clipping. For each pixel:

| Source bit | BLIT_MODE bit 16 | Result |
| --- | --- | --- |
| 1 | either | Incoming byte BLIT_COLOR |
| 0 | 0 | Incoming byte BLIT_MODE bits 15:8 |
| 0 | 1 | No write: the destination byte is unchanged |

Each incoming byte passes through the [logic stage](#logic-modes) with the destination byte, so XOR, AND and OR apply to expanded pixels. A skipped pixel never reaches the stage. The Blitter reads BLIT_MODE and BLIT_COLOR at START.

**Clipping.** The destination clips as in v5. If `c` columns are clipped from the left, `s = c & 7`, the retained source starts at byte `c >> 3` of the row, and pixel columns continue from bit `7 - s`. If `r` rows are clipped from the top, the source advances by `r × stride` bytes. The retained width `W'` and height `H'` are the clipped size, and the retained source is `B = ceil((s + W') / 8)` bytes wide. With `c` a multiple of 8, including the unclipped case, `B` is `ceil(W' / 8)`. Each retained source row must fit its region, and an entirely clipped operation is a zero-edge no-op as in v5.

**Overlap.** When source and destination are the same surface and the byte intervals, with the source `B` bytes wide, intersect, the operation is refused with result 5 whatever the strides. Expand has no ordering rule for intervals that intersect.

**Timing.** The source counts as an operand of width `B` bytes and height `H'`, and the destination as an operand of width `W'`, both under the v5 transfer rule: a row at byte offset `o` needs `ceil(((o & 1) + width) / 2)` transfers. With `T` the total of both operands, every destination transfer counted twice when the mode is not replace:

```text
BLIT_EDGES = 32 + 8 × H' + 2 × T
```

For example, a 64 × 64 expand from scratch with stride 8 into the draw page at an even offset has 256 source and 2,048 destination transfers. In replace mode `T` is 2,304 and BLIT_EDGES is 5,152. In XOR mode `T` is 4,352 and BLIT_EDGES is 9,248. A 13 × 8 expand with an even source offset and stride 8, onto an odd destination offset in a 1,024-byte-stride page, has 8 source transfers and 56 destination transfers (7 per row), so `T` is 64 and BLIT_EDGES is 224. Skipped pixels count: every destination transfer is counted, as for colour-key copy.

**Hardware.** Expand needs a 3-bit select over the fetched source byte and two colour registers in front of the write path. It adds no bus master and no memory port.

## Line

START 5 draws a one-pixel line from BLIT_DST_XY to BLIT_END_XY in BLIT_COLOR on the destination. Both end points are included.

**Operands.** The destination is a buffered draw page or a raw surface (tile RAM, either map or scratch), and its *extent* is the rectangle the line is clipped to (ruling B-R9):

- **A draw page** is addressed as a v5 framebuffer operand: BLIT_DST is the exact mapped framebuffer base and BLIT_DST_STRIDE is zero, else result 4. The extent is the whole page, 640 × 480 or 1024 × 768, and BLIT_SIZE is ignored.
- **A raw destination** follows the v5 raw-operand rules: BLIT_DST addresses a byte of the region, BLIT_SIZE gives the extent's width `W` (1–1024) and height `H` (1–768), BLIT_DST_STRIDE is the row stride and at least `W`, and every row of the extent lies inside the region, else result 4. The extent is that rectangle, and pixel `(x, y)` is the byte at `BLIT_DST + y × stride + x`.
- **A direct framebuffer**, or any surface outside the operand set, gives result 3, as for every v5 destination.

BLIT_DST_XY is the start point in extent coordinates, signed X in bits 15:0 and signed Y in bits 31:16, for both kinds of destination. The v5 rule that a raw operand's XY is zero does not apply to a line, whose XY is a point and not an offset. The source registers are ignored and never refuse a line. A sealed draw page gives result 6, and results 1 and 2 keep their v5 meaning and order. Overlap cannot arise, so result 5 never applies.

**Steps.** With `(x0, y0)` = BLIT_DST_XY and `(x1, y1)` = BLIT_END_XY:

- `dx = x1 − x0`, `dy = y1 − y0`, `ax = |dx|`, `ay = |dy|`, `sx = +1` if `dx ≥ 0` else `−1`, and `sy = +1` if `dy ≥ 0` else `−1`.
- **The major axis** is X when `ax ≥ ay` and Y otherwise. With `ax = ay` the line is an exact diagonal and both readings give the same pixels.
- **The unclipped line** has `N = max(ax, ay) + 1` pixels, numbered `i = 0 … N − 1`. Pixel 0 is `(x0, y0)` and pixel `N − 1` is `(x1, y1)`. A line whose end points are equal is the single pixel `(x0, y0)`.

**The X-major stepper** (`ax ≥ ay`). The error term starts at `e = −ax` with the current pixel `(x0, y0)`. For each later pixel:

1. `x = x + sx` and `e = e + 2 × ay`.
2. If `e > 0`, or `e = 0` and `sy = +1`, then `y = y + sy` and `e = e − 2 × ax`.

**The Y-major stepper** (`ay > ax`) is the same with the axes exchanged: `e` starts at `−ay`, each pixel steps `y` by `sy` and adds `2 × ax`, and `x` steps by `sx`, subtracting `2 × ay`, when `e > 0`, or `e = 0` and `sx = +1`.

**What this draws.** Pixel `i` of an X-major line is `(x0 + sx × i, y0 + sy × k)`, where `k` is the integer nearest to `i × ay / ax`, and an exact half rounds toward +y: up when `sy = +1` and down when `sy = −1`. In other words, each column from `x0` to `x1` gets the pixel nearest to the ideal line through the two end points, with ties toward +y. A Y-major line takes the nearest column in each row, with ties toward +x. So the set of pixels depends only on the two end points and not on their order: exchanging BLIT_DST_XY and BLIT_END_XY draws the same pixels. The stepper visits them from BLIT_DST_XY toward BLIT_END_XY. No pixel is visited twice and every write is hidden by the destination lock until the line retires, so the order is not observable.

For example, (0, 0) to (4, 1) draws (0, 0), (1, 0), (2, 1), (3, 1) and (4, 1): at x = 2 the ideal y is exactly 0.5, which rounds toward +y. From (4, 1) to (0, 0) the same five pixels are drawn.

**Clipping.** The line is clipped to the destination's extent of `width × height`. A pixel of the unclipped line is drawn when `0 ≤ x < width` and `0 ≤ y < height`, and is otherwise skipped. Clipping never moves a pixel or changes the steps: the drawn pixels are exactly the unclipped line's pixels that fall inside the extent.

**The bounding-box test.** Before stepping, four comparisons reject a line whose bounding box misses the extent: both X values below 0, both at least `width`, both Y values below 0, or both at least `height`. Such a line is accepted as a zero-edge no-op, as an entirely clipped rectangle is in v5. Every other line walks all `N` steps from start to end, even when none of its pixels is inside. The stepper never computes where a line enters the extent (ruling B-R8).

**Pixels.** Each drawn pixel's incoming byte is BLIT_COLOR, read at START, and it passes through the [logic stage](#logic-modes) with the byte already there. Because no pixel is visited twice, an XOR line drawn twice restores the destination.

**Range.** End points are signed 16-bit, so `ax` and `ay` are at most 65,535 and `N` at most 65,536. The error term stays within `−2 × 65,535 … 2 × 65,535` and fits a signed 18-bit adder.

**Timing** (ruling B-R8). A line whose bounding box misses the extent takes zero edges. Otherwise, with `P` the drawn pixels and `U = N − P` the undrawn steps, each undrawn step costs one edge, and each drawn pixel is one destination transfer of two edges, counted twice when the mode is not replace. The line has `H = 0`:

```text
BLIT_EDGES = 32 + U + 2 × P      (replace)
BLIT_EDGES = 32 + U + 4 × P      (XOR, AND or OR)
```

For example, a horizontal line of 100 pixels inside the page takes 232 edges in replace mode and 432 in XOR mode. The line (−2, 0) to (2, 0) walks two undrawn steps and draws three pixels: 40 edges in replace mode and 46 in XOR. The line (−1, 0) to (0, −1) has a bounding box that touches the page at (0, 0) but draws nothing, and takes 34 edges.

**Bounds.** `N` is at most 65,536 and `P` at most 1,024, because an X-major line draws at most one pixel per column of an extent at most 1,024 wide, and a Y-major line one per row of at most 768. The longest line therefore takes at most 32 + 65,536 + 3 × 1,024 = 68,640 edges in a logic mode, well inside the 2,365,472-edge maximum, so no line is refused for its length. The shortest nonempty line takes 34 edges: one drawn pixel, or two undrawn steps.

**Hardware.** The stepper is two error adders and a comparator, beside the X and Y counters, the four bounding-box comparisons and the bounds test on each pixel. It adds no bus master and no memory port.

## Queue

A queue is a chain of descriptors in graphics scratch that the Blitter runs one after another without the CPU ([ADR 0031 §3](../../docs/adr/0031-blitter-v2.md#3-the-queue)).

**Descriptors.** A descriptor is 12 little-endian words at a word-aligned scratch address `a`, with `F0260000 ≤ a ≤ F029FFD0`, so that all 48 bytes lie in scratch. These are the *descriptor addresses*.

| Word | Field | Loaded into |
| --- | --- | --- |
| 0 | SRC | BLIT_SRC |
| 1 | DST | BLIT_DST |
| 2 | SRC_XY | BLIT_SRC_XY |
| 3 | DST_XY | BLIT_DST_XY |
| 4 | SRC_STRIDE | BLIT_SRC_STRIDE |
| 5 | DST_STRIDE | BLIT_DST_STRIDE |
| 6 | SIZE | BLIT_SIZE |
| 7 | COLOR | BLIT_COLOR |
| 8 | MODE | BLIT_MODE |
| 9 | END_XY | BLIT_END_XY |
| 10 | START operation, 1–5 | — |
| 11 | Next descriptor address, or 0 for the last entry | — |

A descriptor is *invalid* when word 7 is above 255, word 8 has a reserved BLIT_MODE bit set, word 10 is not 1–5, or word 11 is neither 0 nor a descriptor address. These are the values that a bus write of the same registers, or of BLIT_START, would refuse.

**Starting.** A BLIT_QUEUE write of a value that is not a descriptor address changes nothing and is refused as shown under [Refusals](#refusals). Otherwise:

- **While the Blitter is busy**, which is while BLIT_STATUS BUSY is set, including while another queue runs or waits, the write sets the result field of BLIT_QUEUE_STATUS to 1 and changes nothing else. It starts nothing and raises nothing.
- **Otherwise the write is accepted.** BLIT_QUEUE takes the address, and BLIT_QUEUE_STATUS becomes running, with result 0 and count 0. With BLIT_QUEUE_CONTROL bit 0 clear, the first descriptor's fetch starts in the video tick of the write's own edge. With bit 0 set, the queue *waits*: status bit 1 is set, BLIT_QUEUE_CONTROL bit 0 clears in the same bus transaction, so a later accepted write starts at once unless software sets the bit again, and the fetch starts in the video tick of the next vertical-blank edge, after that edge has published a ready scene and serviced eligible flips ([v5 ordering](mmio-v5.md#same-edge-ordering-and-reset), step 3). So a queue can draw into the draw page that the flip has just freed, and a descriptor that names the draw-page window reaches the new draw page.

**The fetch** (ruling B-R2'). A descriptor is read through the Blitter's scratch port as 24 16-bit halves in address order, two edges each, over 48 *fetch edges* numbered `k = 0 … 47`. Fetch edge 0 is the edge on which the fetch starts: the write's edge, the vertical-blank edge, or the edge after the previous entry retires.

- Half `h`, the 16 bits at byte `2h` of the descriptor, is read in the video tick of fetch edge `k = 2h + 1`. So word `i` has its low half read on fetch edge `4i + 1` and its high half on fetch edge `4i + 3`.
- The bus transaction of an edge comes before its video tick. A CPU write to a half therefore takes effect for this fetch if it is committed in the bus transaction of that half's read edge or earlier, and has no effect on this fetch if it comes later. A word written whole between its two read edges gives the old low half and the new high half.
- The descriptor area is not locked, and no Blitter lock applies during a fetch: only the running entry's locks ever apply.
- During a fetch BLIT_REMAINING is 0 and BLIT_EDGES keeps its previous value. BUSY stays set.

**Admitting an entry.** In the video tick of fetch edge 47, after its last half, the fetched descriptor is admitted:

1. An invalid descriptor stops the queue with result 7. It changes no register.
2. Otherwise words 0–9 are loaded into the registers in the table, where the CPU then reads them back, and the entry is admitted under the [v5 START rules](mmio-v5.md#admission-and-timing) and the rules of this document with operation word 10, except that the queue's own busy state never gives result 1. BLIT_STATUS records the entry's result as for a START. The registers keep the loaded values after the queue ends.
3. A refused entry, results 2–6, stops the queue with that result. It costs no edges beyond its fetch.
4. An accepted entry sets `BLIT_EDGES = 48 + C`, where `C` is the edge count of its operation alone, and `BLIT_REMAINING = C`. Its operation counts down on the `C` edges after fetch edge 47, holding its locks from fetch edge 47 until the bus transaction of its completion edge, as a START's do. An entry whose operation is empty (`C = 0`) retires on fetch edge 47 and holds no locks.
5. The next descriptor address becomes word 11.

A running entry whose destination is scratch can rewrite later descriptors, which are read only when their own fetch comes.

**Retiring.** An entry retires in the video tick of fetch edge `47 + C`, and the count in BLIT_QUEUE_STATUS grows by one, modulo 2^16. If the next descriptor address is 0, or the queue is cancelling, the queue ends on that edge with result 0. Otherwise the next descriptor's fetch edge 0 is the following edge, so the entries follow each other with no idle edge, and a queue of entries `E1 … En` that all retire takes exactly `E1 + … + En` edges from the first fetch edge. A chain may loop back to an earlier descriptor, and then the queue runs until it is cancelled or an entry is refused.

**Ending.** A queue ends when its last entry retires, when an entry is refused or invalid, or when it is cancelled. Interrupt source 7 rises once, in the tick or bus transaction in which the queue ends, and not when an entry retires inside a queue. A single START outside a queue still raises source 7 per blit as in [v10](mmio-v10.md#blitter-signalling).

**BUSY** (ruling B-R3). BLIT_STATUS BUSY is set while BLIT_REMAINING is nonzero or a queue runs or waits, so it stays set from the accepted BLIT_QUEUE write to the queue's end, through every descriptor read, and `BlitWait` returns only at the queue's end. While BUSY is set a START reports result 1, as in v5. While a queue runs, as for an active blit, SUBMIT is refused and flips are not serviced. While a queue only waits for its vertical blank, the Blitter engine is idle: SUBMIT is accepted and the vertical blank services flips before the queue starts. The renderer check is a START rule, so it is made when the entry is admitted, in the tick of its fetch edge 47: if the renderer is still busy then, the first entry of a queue that waited is refused with result 2.

**Cancelling.** GRAPHICS_RELEASE, which the kernel writes at [task end](../abi/kernel-v6.md#graphics-task-end), cancels the queue:

- A waiting queue, or a running one with no entry in flight, ends in the bus transaction of the release, with result 0. A fetch in progress is abandoned and nothing of it is loaded.
- A running queue with an entry in flight sets status bit 2. The entry keeps its work, its locks and its schedule and retires as usual, and then the queue ends with result 0. No later entry is admitted.

Either way source 7 rises once, when the queue ends.

For example, take a queue of two 64 × 64 fills of the draw page, written on edge `q` with BLIT_QUEUE_CONTROL clear. The first fetch runs on edges `q … q + 47`. Its last tick admits the first fill with BLIT_EDGES 4,688 (4,640 + 48) and BLIT_REMAINING 4,640. That fill retires in the tick of edge `q + 4,687`. The second fetch runs on edges `q + 4,688 … q + 4,735`, and the second fill retires in the tick of edge `q + 9,375`, which ends the queue with count 2 and sets PENDING bit 7. BUSY is clear after that tick. A CPU write to the second descriptor's DST_XY, word 3, on edge `q + 4,701` changes both of its halves, one on edge `q + 4,702` changes only Y, its high half, and one on edge `q + 4,704` or later changes neither.

### Queue status

BLIT_QUEUE_STATUS is read-only.

| Bits | Field |
| --- | --- |
| 0 | Running: set from an accepted BLIT_QUEUE write until the queue ends, including while it waits |
| 1 | Waiting for the vertical blank |
| 2 | Cancelling: GRAPHICS_RELEASE arrived while an entry was in flight |
| 3 | Reserved, reads 0 |
| 7:4 | Result: 0 from an accepted write, and when the queue ran to its end or was cancelled; 1 when the last BLIT_QUEUE write found the Blitter busy, which a busy write sets even while a queue runs or waits; 2–6 the START result of the entry that stopped it, and 7 an invalid descriptor |
| 15:8 | Reserved, reads 0 |
| 31:16 | Entries completed by the current or last queue, modulo 2^16 |

**Hardware.** The queue is a small descriptor-fetch state machine in front of the register file: a 6-bit fetch-edge counter, a 12-word descriptor buffer and an address register. It reads the 24 halves of a descriptor through the Blitter's existing scratch port and adds no bus master and no memory port.

## Raster regions

Sixteen raster regions generalise the Amiga's per-row display pointers to rectangles ([ADR 0031 §4](../../docs/adr/0031-blitter-v2.md#4-copper-display-targets-and-raster-regions)). Each one shows a rectangle of the framebuffer at a place on the screen, rotated in place by a scroll offset, so a pane scrolls by changing one word and drawing only the rows or columns it exposes.

### Registers

Region `i`, for `i` from 0 to 15, is four words at `F005C200 + 16 × i`. Every field is unsigned.

| Offset | Name | Bits 15:0 | Bits 31:16 |
| --- | --- | --- | --- |
| `200 + 16i` | REGION_ORIGIN | Screen X | Screen Y |
| `204 + 16i` | REGION_SIZE | Width W | Height H |
| `208 + 16i` | REGION_SOURCE | Framebuffer X of the region's top-left pixel | Framebuffer Y |
| `20C + 16i` | REGION_SCROLL | Scroll X | Scroll Y |

The words are read and write, take aligned full-word accesses, and accept every value: no write is refused for its value. A read returns the value last written. Each vertical blank copies all 64 working words to display copies, in step 3 of the [v5 same-edge ordering](mmio-v5.md#same-edge-ordering-and-reset) beside the presentation and glyph registers, and composition reads only the display copies and the Copper's moves of them. A write therefore takes effect from the next frame.

### Which regions show

A region with W or H zero is *disabled*. Otherwise it is *invalid* when any of these holds, for a raster of width R and height R' (640 × 480 or 1024 × 768):

- scroll X is not smaller than W, or scroll Y is not smaller than H;
- `source X + W > R` or `source Y + H > R'`, so the source rectangle passes the raster's edge.

An invalid region shows nothing, as if disabled. The screen rectangle may pass the raster's edge: only the part on the raster shows. Because the scroll is smaller than the size and the source lies inside the raster, the hardware never needs a general modulo, only one compare and one subtract per axis.

**When the check is made** (ruling B-R4). A region is checked against its words as they stand on each raster row: the display copies at the start of the frame, and after that row's Copper moves on any row whose moves change one of the region's words. All of a row's moves are applied before that row's check, so moves to the size and the scroll on the same row may pass through an invalid pair without effect. A region found invalid on a row is disabled from that row until a later move makes it valid, or until the next frame, which starts again from the display copies. The check depends on the raster size, so the same words can be valid in raster 1 and invalid in raster 0. The raster size is the one the frame is composed in, so a raster switch is picked up at the start of the next frame, when every region is checked again from its display copies.

### Mapping a pixel

For raster pixel `(rx, ry)`, a region *contains* the pixel when it is neither disabled nor invalid on row `ry` and its screen rectangle `[X, X + W) × [Y, Y + H)` holds the pixel. The region that shows the pixel is the lowest-numbered of regions 1–15 that contains it. If none of them does, it is region 0 when region 0 contains it (ruling B-R12). With that region:

```text
u = rx − X + scroll X,  minus W if the result is at least W
v = ry − Y + scroll Y,  minus H if the result is at least H
index = framebuffer[source Y + v][source X + u]
```

The framebuffer is the page being shown, the same one composition reads without regions. A pixel that no region shows takes `framebuffer[ry][rx]`, as in v10.

Among regions 1–15 the lowest index wins wherever they overlap. Region 0 is the background: it shows only where none of regions 1–15 does, so panes placed in regions 1–15 show over the reset identity without touching region 0.

For example, with region 0 at its reset identity, region 1 at origin (100, 100), size 200 × 300, source (100, 100) and scroll (0, 10) shows framebuffer row 110 on screen row 100, row 399 on screen row 389 and row 100 on screen row 390: its own rectangle rotated up by 10 rows. Region 2 beside it at (400, 100) with scroll (0, 37) rotates its own rectangle by 37 rows, and the pixels between and around them come from region 0, which shows the framebuffer in place.

### Composition

Regions change only step 1 of [v4 composition](mmio-v4.md#presentation-and-composition): the index `i` of raster pixel `(rx, ry)` is the region-mapped index above, then coloured through the raster palette in force for that row. Step 2 compares that mapped index with PRESENT_KEY, so key holes move with the raster image that a region shows. The scene window keeps its own origin and clip, the glyph plane its own origin, and the text plane of raster 0 is unchanged: regions move only the raster.

**Hardware.** Per pixel, 16 rectangle comparisons and a priority encoder over regions 1–15, with region 0 as the fallback, pick the region, and one add and one subtract-on-overflow per axis form the scanout address. The checks above are a few comparators per region, evaluated when a region's words change. No general modulo is needed, and nothing here adds a bus master or a memory port.

### Reset

Reset sets region 0, working and display, to origin (0, 0), size 1024 × 768, source (0, 0) and scroll (0, 0), which shows every pixel of raster 1 in place, and clears regions 1–15, which disables them. In raster 0 region 0's source passes the 640 × 480 edge, so it is invalid there and raster 0 shows the framebuffer in place too. GRAPHICS_RELEASE does not change the table. The kernel's graphics task-end restore writes the reset table ([kernel v6](../abi/kernel-v6.md#graphics-task-end)), and its save and reset of the table when a program borrows the screen belong to ADR 0028.

## Display Copper targets

The [v5 display Copper](mmio-v5.md#display-targets) gains these targets:

| Target | Effect |
| --- | --- |
| `005` | GLYPH_CONTROL, obeying its [v10 value rule](mmio-v10.md#registers) |
| `006` | GLYPH_FONT, obeying its v10 value rule |
| `007` | GLYPH_ORIGIN. Every value is valid |
| `040`–`07F` | Region `i`, word `j`, as target `040 + 4i + j`: ORIGIN, SIZE, SOURCE or SCROLL. Every value is valid |

Targets `008`–`03F` and `080`–`0FF` remain invalid. Each move follows the v5 rules: it is applied before the first pixel of its row and stays in force for the rest of the frame until another move to the same target, the rows are nondecreasing with at most eight moves per row, and a bad target or a value that a bus write of the register would refuse invalidates the whole list, which then uses the base settings for the whole frame. The base settings are the display copies latched at vertical blank. A move changes no register, and the registers keep reading their working values.

**The glyph plane per band.** A move to `005`–`007` takes effect from its own raster row. The glyph plane computes each row's cell row and glyph row from the origin, cell size and font in force on that row, so a move in the middle of a cell row splits the cell: rows above the move keep the old font, origin or cell size, and rows from the move on use the new ones. For example, with 8 × 16 cells and origin 0, cell row 25 covers raster rows 400–415, and a GLYPH_FONT move at row 408 draws rows 400–407 of each cell in that row from the old font and rows 408–415 from the new one. GLYPH_CONTROL with the enable bit clear over a band shows the raster and the scene there. In raster 0 these moves are validated and have no visible effect, as GLYPH_CONTROL has none.

**Regions per band.** A move to `040`–`07F` changes that region's word from its own row, and the region is checked on that row as described under [Which regions show](#which-regions-show). A list can thus scroll a band of a region, change a source part-way down, or reuse a region further down the screen by moving its origin.

## Refusals

Under the native v5.1 profile these rows extend the [v7 refusal table](mmio-v7.md), as ruling G-R1 of the glyph plan and [ADR 0031](../../docs/adr/0031-blitter-v2.md) require. The legacy profile observes ERROR on each.

| Device and rejection condition | Reason |
| --- | --- |
| BLIT_MODE access with a proper partial lane mask | Width |
| BLIT_MODE write with any of bits 7:2 or 31:17 set | Value |
| BLIT_END_XY access with a proper partial lane mask | Width |
| BLIT_QUEUE, BLIT_QUEUE_CONTROL or BLIT_QUEUE_STATUS access with a proper partial lane mask | Width |
| BLIT_QUEUE write of a value that is not a descriptor address | Value |
| BLIT_QUEUE_CONTROL write with any of bits 31:1 set | Value |
| BLIT_QUEUE_STATUS write | Direction |
| REGION_ORIGIN, REGION_SIZE, REGION_SOURCE or REGION_SCROLL access with a proper partial lane mask | Width |

BLIT_MODE, BLIT_END_XY, BLIT_QUEUE, BLIT_QUEUE_CONTROL and the region words are read and write, so no Direction refusal applies to them, and no region word write is refused for its value. A BLIT_QUEUE write that finds the Blitter busy is not a refusal: it returns READY and reports result 1 in BLIT_QUEUE_STATUS. Offsets in the page that have no entry are unmapped and return ERROR in both profiles.

## Reset and device state

Reset clears BLIT_MODE, BLIT_END_XY and the queue registers, and ends no queue because none can run. The Blitter v2 state needs no new bytes, because it fits words that v10 reserved; only the [region table](#raster-regions) below grows the array. BLIT_MODE occupies video word 41, BLIT_END_XY video word 42, BLIT_QUEUE video word 43, BLIT_QUEUE_CONTROL video word 44, BLIT_QUEUE_STATUS video word 45, exactly as it reads, the address of the descriptor being fetched or fetched next video word 46, the number of fetch edges completed (0–47) video word 47, and the descriptor buffer video words 48–59, word `i` of the descriptor in word `48 + i`, all previously reserved and zero. The admitted operation's logic mode travels in bits 5:4 of the internal active-command word, beside the operation in bits 2:0, the colour in bits 15:8 and, for expand, the source bit shift `s` in bits 18:16, so that a snapshot taken during a blit can check BLIT_EDGES. An active line has no source, so its active source word is zero and its active source offset and stride words hold the admitted start and end points. Its active destination offset, stride and size are the extent: offset zero, the page width and the page size for a draw page, or the resolved raw rectangle, which must fit its region. Validation walks the stepper over those end points to recompute `U`, `P` and BLIT_EDGES. State validation refuses a stored BLIT_MODE that a bus write would refuse, and an active blit whose stored BLIT_EDGES does not equal the cost of its operation and mode. Queue state validation requires:

- BLIT_QUEUE_CONTROL at most 1, and BLIT_QUEUE zero or a descriptor address;
- a status with its reserved bits clear and result at most 7, waiting only while running, and cancelling only while running and not waiting;
- a next address of zero when no queue runs, a descriptor address while one waits, and zero or a descriptor address while one runs;
- fetch progress below 48, and with `p` edges completed, every buffer half `h ≥ p / 2`, rounded down, zero;
- no fetch progress unless a queue runs, does not wait and has no entry in flight;
- while a queue waits, no blit in flight;
- while one runs with no entry in flight, which is between entries or during a fetch, a nonzero next address and no cancel;
- while one runs with an entry in flight, BLIT_EDGES equal to 48 plus the cost of the active operation, and BLIT_REMAINING at most that cost.

A snapshot taken during a fetch therefore restores the partly filled buffer and continues on the same edge.

**Regions.** The device state array grows by 512 bytes, from 40,291,200 to 40,291,712. The region table starts at `CONS32_REGION_OFFSET` (40,291,200): the 64 working words, region `i` word `j` at word `4i + j`, then the 64 display copies in the same order. Every value of every word is valid state, because whether a region shows is computed from its words on each row and is not stored. The display Copper's state stays where v5 keeps it, and state validation scans an effective display list with the targets above, so a stored list that moves a glyph register to a refused value or names target `008`–`03F` or `080`–`0FF` is refused. BLIT_EDGES may be at most 2,365,520, the longest operation plus a descriptor read. [Snapshot format v15](../snapshots/format-v15.md) carries this state and the larger array, and [C/Odin ABI v18](../abi/c-odin-v18.md) defines the size (ruling B-R1). A v14 file loads with every Blitter v2 register, the queue and the region table at reset.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
