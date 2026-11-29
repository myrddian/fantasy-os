# CONS-32 peripherals v11

Peripherals v11 extends [v10](mmio-v10.md) with Blitter v2 ([ADR 0031](../../docs/adr/0031-blitter-v2.md)): a second video register page and destination logic modes. The expand operation (START 4), the line operation (START 5) and the descriptor queue are defined below. Later tasks of the ADR add the Copper targets and raster regions to this document. This revision defines the register page, BLIT_MODE, BLIT_END_XY, the logic modes, expand, line and the queue, and everything else keeps its v10 contract, including every v5 Blitter rule that this document does not change.

## The register page

The video registers grow into `F005C100–F005C1FF`, because `F005C000–F005C0FF` is full. The page takes aligned full-word accesses and follows the access rules of the [v4 video registers](mmio-v4.md). The page at `F005C200–F005C2FF` is reserved for raster regions. Every offset in `100–1FF` without an entry below is unmapped and returns ERROR in both profiles, as do offsets from `200` up until a later task maps them.

| Offset | Name | Access | Reset | Meaning |
| --- | --- | --- | --- | --- |
| `100` | BLIT_MODE | R/W | 0 | See below |
| `104` | BLIT_END_XY | R/W | 0 | Line end point: signed X in bits 15:0 and signed Y in bits 31:16. Every value is accepted |
| `108` | BLIT_QUEUE | R/W | 0 | Scratch address of the first [queue](#queue) descriptor. A write starts the queue |
| `10C` | BLIT_QUEUE_CONTROL | R/W | 0 | Bit 0: the next accepted BLIT_QUEUE write waits for the next vertical blank. Bits 31:1 are reserved, written as zero |
| `110` | BLIT_QUEUE_STATUS | R | 0 | See [Queue status](#queue-status) |

A read of BLIT_MODE, BLIT_END_XY or BLIT_QUEUE_CONTROL returns the value last written, and a read of BLIT_QUEUE returns the address of the last queue that was accepted. The [Blitter](mmio-v5.md#blitter) reads BLIT_MODE and BLIT_END_XY at START and keeps what it needs with the admitted operation, so a write while a blit runs affects only the next START.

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

The longest blit is now a full 1024 × 768 copy or fill in a logic mode, at most 2,365,472 edges (32 + 8 × 768 + 2 × 3 × 393,216). The v10 interrupt latency bound grows with it, and software that must bound the latency splits a blit into bands.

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
- **Otherwise the write is accepted.** BLIT_QUEUE takes the address, and BLIT_QUEUE_STATUS becomes running, with result 0 and count 0. With BLIT_QUEUE_CONTROL bit 0 clear, the first descriptor's fetch starts in the video tick of the write's own edge. With bit 0 set, the queue *waits*: status bit 1 is set, and the fetch starts in the video tick of the next vertical-blank edge, after that edge has published a ready scene and serviced eligible flips ([v5 ordering](mmio-v5.md#same-edge-ordering-and-reset), step 3). So a queue can draw into the draw page that the flip has just freed, and a descriptor that names the draw-page window reaches the new draw page.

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

**BUSY** (ruling B-R3). BLIT_STATUS BUSY is set while BLIT_REMAINING is nonzero or a queue runs or waits, so it stays set from the accepted BLIT_QUEUE write to the queue's end, through every descriptor read, and `BlitWait` returns only at the queue's end. While BUSY is set a START reports result 1, as in v5. While a queue runs, as for an active blit, SUBMIT is refused and flips are not serviced. While a queue only waits for its vertical blank, the Blitter engine is idle: SUBMIT is accepted and the vertical blank services flips before the queue starts. If the renderer is still busy when the waiting queue starts, its first entry is refused with result 2.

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
| 7:4 | Result: 0 while running and when the queue ran to its end or was cancelled, 1 when the last BLIT_QUEUE write found the Blitter busy, 2–6 the START result of the entry that stopped it, and 7 an invalid descriptor |
| 15:8 | Reserved, reads 0 |
| 31:16 | Entries completed by the current or last queue, modulo 2^16 |

**Hardware.** The queue is a small descriptor-fetch state machine in front of the register file: a 6-bit fetch-edge counter, a 12-word descriptor buffer and an address register. It reads the 24 halves of a descriptor through the Blitter's existing scratch port and adds no bus master and no memory port.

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

BLIT_MODE, BLIT_END_XY, BLIT_QUEUE and BLIT_QUEUE_CONTROL are read and write, so no Direction refusal applies to them. A BLIT_QUEUE write that finds the Blitter busy is not a refusal: it returns READY and reports result 1 in BLIT_QUEUE_STATUS. Offsets in the page that have no entry are unmapped and return ERROR in both profiles.

## Reset and device state

Reset clears BLIT_MODE, BLIT_END_XY and the queue registers, and ends no queue because none can run. The device state array does not grow: BLIT_MODE occupies video word 41, BLIT_END_XY video word 42, BLIT_QUEUE video word 43, BLIT_QUEUE_CONTROL video word 44, BLIT_QUEUE_STATUS video word 45, exactly as it reads, the address of the descriptor being fetched or fetched next video word 46, the number of fetch edges completed (0–47) video word 47, and the descriptor buffer video words 48–59, word `i` of the descriptor in word `48 + i`, all previously reserved and zero. The admitted operation's logic mode travels in bits 5:4 of the internal active-command word, beside the operation in bits 2:0, the colour in bits 15:8 and, for expand, the source bit shift `s` in bits 18:16, so that a snapshot taken during a blit can check BLIT_EDGES. An active line has no source, so its active source word is zero and its active source offset and stride words hold the admitted start and end points. Its active destination offset, stride and size are the extent: offset zero, the page width and the page size for a draw page, or the resolved raw rectangle, which must fit its region. Validation walks the stepper over those end points to recompute `U`, `P` and BLIT_EDGES. State validation refuses a stored BLIT_MODE that a bus write would refuse, and an active blit whose stored BLIT_EDGES does not equal the cost of its operation and mode. Queue state validation requires:

- BLIT_QUEUE_CONTROL at most 1, and BLIT_QUEUE zero or a descriptor address;
- a status with its reserved bits clear and result at most 7, waiting only while running, and cancelling only while running and not waiting;
- a next address of zero when no queue runs, a descriptor address while one waits, and zero or a descriptor address while one runs;
- fetch progress below 48, and with `p` edges completed, every buffer half `h ≥ p / 2`, rounded down, zero;
- no fetch progress unless a queue runs, does not wait and has no entry in flight;
- while a queue waits, no blit in flight;
- while one runs with no entry in flight, which is between entries or during a fetch, a nonzero next address and no cancel;
- while one runs with an entry in flight, BLIT_EDGES equal to 48 plus the cost of the active operation, and BLIT_REMAINING at most that cost.

A snapshot taken during a fetch therefore restores the partly filled buffer and continues on the same edge. BLIT_EDGES may be at most 2,365,520, the longest operation plus a descriptor read. Snapshots and the C and Odin ABI keep their v14 and ABI 17 contracts in this revision, and the format that carries BLIT_MODE is defined with the rest of Blitter v2.
