<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v5

Peripherals v5 extends [v4](mmio-v4.md) with two Copper lists, buffered raster pages and a Blitter.
IRQ PENDING, ENABLE and ACK retain the seven-source mask `7F`. The Blitter is polled.

## Video registers

These offsets extend the video block at `F005C000`. Registers take aligned full-word accesses.
Reading a write-only register, a write to a read-only register, an unassigned offset, or a set
reserved bit returns bus ERROR and changes no state. Every added readable register resets to zero.

| Offset | Register | Access | Meaning |
| --- | --- | --- | --- |
| `094` | SCENE_COPPER | R/W | Enable in bit 0, bank select in bit 1 |
| `098` | SCENE_COPPER_STATUS | R | Last accepted SUBMIT's effective selection and validation result |
| `09C` | DISPLAY_COPPER | R/W | Enable in bit 0, bank select in bit 1 |
| `0A0` | DISPLAY_COPPER_STATUS | R | Current frame's effective selection and validation result |
| `0A4` | RASTER_BUFFER_CONTROL | R/W | Requested buffered mode, bit 0 for 640 × 480 and bit 1 for 1024 × 768 |
| `0A8` | RASTER_BUFFER_STATUS | R | Active modes in bits 1:0, private front page indices in bits 5:4, pending flips in bits 9:8 |
| `0AC` | RASTER_FLIP | W | Request a flip for each set raster bit in bits 1:0 |
| `0B0` | GRAPHICS_RELEASE | W | Write 1 to clear both working Copper selects, clear the requested buffered modes and cancel pending flips |
| `0B4` | RASTER_FLIPS_640 | R | Published flips for 640 × 480, modulo 2^32 |
| `0B8` | RASTER_FLIPS_1024 | R | Published flips for 1024 × 768, modulo 2^32 |
| `0C0` | BLIT_STATUS | R | BUSY in bit 0, last START result in bits 7:4 |
| `0C4` | BLIT_START | W | 1 copy, 2 fill, 3 colour-key copy |
| `0C8` | BLIT_EDGES | R | Duration of the last accepted blit |
| `0CC` | BLIT_REMAINING | R | Edges remaining in the active blit, or 0 |
| `0D0`, `0D4` | BLIT_SRC, BLIT_DST | R/W | Absolute source and destination base addresses |
| `0D8`, `0DC` | BLIT_SRC_XY, BLIT_DST_XY | R/W | Signed X in bits 15:0 and signed Y in bits 31:16 |
| `0E0`, `0E4` | BLIT_SRC_STRIDE, BLIT_DST_STRIDE | R/W | Unsigned byte strides for raw VRAM |
| `0E8` | BLIT_SIZE | R/W | Unsigned width in bits 15:0 and height in bits 31:16 |
| `0EC` | BLIT_COLOR | R/W | Fill byte or transparent source index in bits 7:0 |

A Copper status word has the effective selection in bits 1:0, bad-list flag in bit 8 and the
zero-based bad-entry index in bits 25:16. An effective selection has enable set and names one bank,
or is zero. A disabled selection clears the entire status at the next latch. An invalid selection
sets the bad-list flag and index with an effective selection of zero.

A RASTER_FLIP write must request at least one bit. Each requested raster must have its mode both
active and requested in RASTER_BUFFER_CONTROL. An invalid request returns ERROR without changing any
pending bit. Repeating a pending request is idempotent. GRAPHICS_RELEASE accepts only 1 and can be
written in any engine state. A blit already admitted keeps its original work, duration and locks.

## Copper lists

[Bus memory v4](../bus/memory-v4.md) maps two banks for scene Copper and two for display Copper.
A valid enabled bank latches at an accepted SUBMIT for scene Copper or at vertical blank for display
Copper. The scene bank is write-protected until the render becomes ready. The display bank is
write-protected until a later vertical blank deactivates or replaces it. Reads are allowed.
The non-active bank is writable, including on the bus edge immediately before a same-edge latch.
The status of a completed scene render remains readable until the next SUBMIT.

A bank holds 1,024 entries, each two little-endian words. All locations are initially zero.

| Entry | First word | Second word |
| --- | --- | --- |
| END | 0 | 0 |
| MOVE | Bit 31 set, bits 30:20 zero, target bits 19:10, line bits 9:0 | Target value |

A MOVE specifies a zero-based row and is applied before that row's first sample. It remains in force
for the following rows until another MOVE for that target or a new render or frame. The rows must be
nondecreasing, with at most eight moves per row and one required END. Same-row moves execute in list
order. Entries after END are ignored. A bad encoding, target, value, row, ordering or ninth move
invalidates the whole list. A bank full of MOVE entries has a missing END at entry 1,023. The first
invalid entry wins when multiple entries are malformed. An invalid list uses base settings for the
entire render or frame.

### Scene targets

Scene lines range from 0 through 479. The viewport is the submitted SCENE_SIZE. Valid moves beyond
its bottom are validated but produce no writes. Each render starts from the submitted working
registers. Neither an override nor a later working-register write mutates the already rendered
indices. Each value follows the [v4 register's value rule](mmio-v4.md#video-registers).

| Target | Register |
| --- | --- |
| `000` | BACKDROP |
| `001`, `002` | BG0_SCROLL, BG1_SCROLL |
| `003`–`006` | BG1_PA, BG1_PB, BG1_PC, BG1_PD |
| `007`, `008` | BG1_REF_X, BG1_REF_Y |

The base render duration remains `512 + ceil(B / 8) + ceil(S / 4)`. Add one edge per checked entry
through and including END or the first invalid entry. A valid list also adds one edge per MOVE
before END, including moves below the viewport. An invalid list adds only its checked entries.
A disabled list adds zero edges. The largest duration is 177,663 edges. Sprites use the v4 rules.

### Display targets

Display lines range from 0 through 767. Composition applies moves by the current raster output row
and skips rows outside its height. Each frame starts from the v4 vertical-blank presentation and
scene-palette copies. For a valid enabled list it also uses a raster palette copy taken at that
vertical blank. All overrides are local to composition, and data and registers remain readable at
their working values. The raster palette component of text continues to use the working palette,
including the cursor.

| Target | Effect |
| --- | --- |
| `000`–`004` | PRESENT_CONTROL, PRESENT_ORIGIN, PRESENT_CLIP_ORIGIN, PRESENT_CLIP_SIZE, PRESENT_KEY, obeying v4 values |
| `100`–`1FF` | Set raster palette index 0–255 to RGB in bits 23:0, high byte zero |
| `200`–`2FF` | Set scene palette index 0–255 to RGB in bits 23:0, high byte zero |

The v4 raster, scene and text ordering and key comparison still apply. On each raster row, use
that row's effective presentation settings and palettes. With origin `(OX, OY)` and scale `s`, a
covered output pixel `(rx, ry)` samples scene pixel `((rx − OX) / s, (ry − OY) / s)`, after the v4
clip and extent checks. At 2× both output rows for one scene row can use different display
overrides. Scene palette targets recolour the published indices without altering them.

## Buffered rasters

Each raster retains a direct framebuffer and has two private buffered pages of the same dimensions.
In direct mode the mapped framebuffer and composition both use the direct store. In buffered mode
the mapped framebuffer is the draw page, while composition reads the other page, the front.
The private front index is retained across disable and re-enable. Therefore only a flip can
publish what was drawn into the private draw page. All surfaces and front indices reset to zero.
Disabling a mode restores its direct store without copying or changing any pixels.

An accepted flip seals the draw page against CPU writes and new blits to it. CPU reads use the
regular Blitter lock rules. The flip stays pending until the first vertical blank at which the
Blitter has retired and that raster remains enabled. The page indices exchange, the flip count
increments and the seal is removed. A pending flip is canceled when its mode is disabled or
GRAPHICS_RELEASE is written.

## Blitter

Copy writes each source byte. Colour-key copy skips a write when its source byte equals BLIT_COLOR.
Fill writes BLIT_COLOR without an input surface. The destination may be a buffered draw page,
tile RAM, either map, or scratch. Copy sources also include a direct framebuffer when its mode is
disabled. Sprite RAM, palettes, Copper banks, private scene buffers and main RAM are outside the
Blitter's operand set.

### Rectangle resolution

Width must be 1–1024 and height 1–768. Fill ignores all source settings. For a framebuffer operand,
BASE must be the exact mapped framebuffer base, XY is its signed top-left coordinate and STRIDE
must be zero. The resolved stride is the raster's width. A direct framebuffer cannot be a
destination. A raw operand's BASE must address a byte in the corresponding tile, map or scratch
region. Its XY must be zero and its STRIDE must be at least the requested width.

Coordinates `(u, v)` start at `(0, 0)` in the requested rectangle and index both operands. Clip
the coordinate rectangle jointly to the extents of every framebuffer operand. For example, clipping
two columns from the left of a framebuffer destination advances the raw source by two bytes.
The clipped bounds determine all addresses, timing and writes. Each retained raw row must fit
its original region. Calculate bounds without address wraparound. An entirely clipped operation is
accepted as a zero-edge no-op once the operand types and requested shape have been validated.
A requested draw page that is sealed refuses even an empty transfer.

If the operands resolve to the same physical surface, compare the byte intervals from the first
retained row start through the exclusive end of the last retained row. If those intervals
intersect and strides differ, refuse the transfer. This test also covers interval gaps in a
strided rectangle. If intervals intersect and strides are equal, visit bytes in descending
address order when destination starts after source, or ascending order otherwise. The result
is as if each processed byte were read from the pre-START source. Distinct surfaces and disjoint
intervals can use ascending order.

### Admission and timing

The START operand selects the operation. Its aligned full-word writes of 1–3 report these results
in BLIT_STATUS and return READY, including rejected starts. Test results in the order shown.

| Result | Meaning |
| --- | --- |
| 1 | A blit is active |
| 2 | The scene renderer is busy |
| 3 | Source or destination is outside the operand set |
| 4 | Invalid operand format, rectangle size or retained raw bounds |
| 5 | Intersecting intervals on one surface with unequal strides |
| 6 | Destination is a sealed draw page |
| 0 | Accepted |

Rejection preserves the active descriptor, pixels, BLIT_EDGES and BLIT_REMAINING. BUSY reflects
whether BLIT_REMAINING is nonzero independently of the last START result. Argument registers are
writable at any time. The admitted operation uses its own physical surface IDs, resolved offsets,
strides, dimensions and colour. Source and destination coordinate and stride arguments after
START affect only a later operation.

For a nonempty clipped rectangle of width `W` and height `H`, a row at byte offset `o` requires
`ceil(((o & 1) + W) / 2)` 16-bit transfers for that operand. Count source and destination
transfers, omitting the source for fill. Count every destination transfer for colour-key copy,
including rows where all source pixels are transparent. With `T` total transfers:

```text
BLIT_EDGES = 32 + 8 × H + 2 × T
```

The maximum is 1,579,040 edges for a full 1024 × 768 copy. A framebuffer row needs at most
512 transfers per operand. Any transfer with a raw operand has at most 262,144 retained bytes,
because its rows are disjoint and fit within that operand's region.

The accepted START edge counts first. Before the tick of edge `start + BLIT_EDGES − 1`, the
Blitter is busy, CPU writes to its physical source surface return ERROR and CPU reads and writes to
its physical destination return ERROR. These whole-surface locks apply in every CPU window that
resolves to the same physical surface. The destination rule takes priority if source and destination
are the same. Unrelated accesses retain their existing behavior. During an active blit, SUBMIT
returns ERROR. The Blitter accepts work while the renderer is ready for publish, because the
renderer has completed its reads and writes. An empty accepted operation sets BLIT_EDGES and
BLIT_REMAINING to zero immediately and holds no locks.

Software polls BLIT_STATUS before accessing operands. Before START it can avoid a refused result
by checking both that the Blitter is idle and that the renderer is idle or ready. Before SUBMIT
it checks both that the Blitter is idle and that STATUS bits 1:0 are zero.
In native mode a bus ERROR can become a memory-error trap that terminates the task.
See the [native trap rules](../isa/native-v3.md#trap-delivery).

## Same-edge ordering and reset

1. The bus transaction uses pre-edge locks and routing. Its committed writes are visible to the
   video tick.
2. Render and blit countdowns retire. The locks remain in effect for the bus transaction of a
   completion edge.
3. At vertical blank, the device latches presentation registers and palettes, including the
   raster copy for a valid display Copper list, and selects the display Copper bank. It publishes
   a ready scene, applies buffered-mode transitions, and services eligible flips.
4. FRAME and IRQ 6 update as in v4.

Turning a buffered mode off wins over its pending flip. A mode change leaves any admitted blit's
physical surfaces and countdown intact. A flip can publish on its Blitter completion edge. With
GRAPHICS_RELEASE before the tick, that edge cannot publish a previously requested flip. Selecting
a Copper bank and changing the selection both follow the bus-before-tick order. The scene Copper
latches at accepted SUBMIT and reads the working values already present before that edge.

Reset clears the new register words, palette copy, lists, scratch and private pages. It retains
the v4 disk and sound reset behavior.

Superseded by [peripherals v6](mmio-v6.md), which adds the RAM_SIZE register.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
