<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0031 · Blitter v2, raster regions and Copper targets: freeing the CPU

**Status:** Accepted (implemented on branch blitter-v2). The owner decided on 2026-11-29 that the Blitter should be a parallel accelerator, not a fallback for what the CPU can't do. It works on graphics memory through its own ports, so every job it takes is CPU time handed back to the program. Items marked *ruling* were decided by the writer and are open to the owner's correction.

## Context

The v5 Blitter copies, fills and colour-key copies rectangles of 8-bit pixels ([peripherals v5](../../spec/devices/mmio-v5.md#blitter)). [ADR 0030](0030-glyph-plane.md) adds a completion interrupt (source 7) and makes Blitter locks wait instead of failing. Two gaps keep it from being a real accelerator:

- **The CPU still drives every blit.** It writes the registers and starts the blit, then must come back for the next one, so a frame of many small blits keeps the CPU busy.
- **It can do only three things.** Lines, 1-bit images, masks and overlays still fall to the CPU. The Amiga's Blitter did those through minterm logic, line mode and template blits.

Features that exist only because of bitplanes (bit shifts and first or last word masks) are not needed, because our pixels are bytes.

The [Copper](../../spec/devices/mmio-v5.md#copper) has two lists:
- the **scene list**, latched at SUBMIT, moves scene registers per scene row;
- the **display list**, latched at vertical blank, moves presentation registers and palette entries per raster row.

The glyph plane's registers are not yet Copper targets.

**Hardware assumption.** Blitter parallelism depends on graphics memory being on its own memory device, separate from main RAM. On the MiSTer-class reference that means main RAM in the SDRAM module and graphics memory in the DDR3 next to it, as ADR 0017's "reserves external memory service for the Blitter" already implies. A board that shares one memory device must model the contention in its timing, not hide it.

## Decision

### 1. The register page

The video block grows into `F005C100–F005C1FF` (*ruling*: `F005C000–F005C0FF` is full once ADR 0030 takes `0F0–0F8`). Access rules are those of the v4 video registers.

| Offset | Name | Access | Meaning |
| --- | --- | --- | --- |
| `100` | BLIT_MODE | R/W | Bits 1:0 destination logic: 0 replace, 1 XOR, 2 AND, 3 OR. Bits 15:8 the expansion background colour. Bit 16 expansion background transparent |
| `104` | BLIT_END_XY | R/W | Line end point, signed X bits 15:0 and Y bits 31:16 |
| `108` | BLIT_QUEUE | R/W | Scratch address of the first queue descriptor. A write starts the queue |
| `10C` | BLIT_QUEUE_CONTROL | R/W | Bit 0: start the next queue write at the next vertical blank instead of at once. One-shot: it clears when that queue starts waiting (*ruling* B-R19) |
| `110` | BLIT_QUEUE_STATUS | R | Bit 0 running (also while waiting), bit 1 waiting for vertical blank, bit 2 cancelling, bits 7:4 the result of the entry that stopped it, bits 31:16 entries completed |

### 2. Operations

BLIT_START keeps 1 copy, 2 fill and 3 colour-key copy, and adds two operations:

| START | Operation | Effect |
| --- | --- | --- |
| 4 | Expand | Reads a 1-bit source and writes BLIT_COLOR for set bits and the BLIT_MODE background for clear bits, or skips them when bit 16 is set. Bit 7 of each source byte is leftmost, as in Font RAM. The source stride is in bytes |
| 5 | Line | Draws a one-pixel line from BLIT_DST_XY to BLIT_END_XY in BLIT_COLOR on the destination. The line is clipped to the destination's extent, with Bresenham steps that are fixed by the spec so every host draws the same pixels. The source is ignored |

**Logic modes.**
- Every written byte goes through the BLIT_MODE logic with the byte already there. This applies to copy, fill, the written bytes of key copy and expand, and line pixels.
- A mode other than replace reads each destination transfer first.

**Operands, clipping, overlap and admission results** keep the v5 rules, with one exception (*ruling* B-R7): expand refuses any intersection of its source and destination on the same surface with result 5, whatever the strides, because one source byte writes eight destination bytes and no ordering rule can keep that exact. Expand's source must be a raw operand: scratch, tile RAM or a map. A line's destination follows the buffered and raw rules (*ruling* B-R9): a buffered draw page is clipped to the whole page, and a raw destination (scratch, tile RAM or a map) to the BLIT_SIZE rectangle at BLIT_DST with BLIT_DST_STRIDE, under the v5 raw-operand rules, with the line's coordinates relative to it. For a line, BLIT_DST_XY is the start point, relative to the raw rectangle, so the v5 rule that a raw operand's XY is zero does not apply (*ruling* B-R10). A direct framebuffer stays refused ([peripherals v11](../../spec/devices/mmio-v11.md#line)).

**Timing** keeps `BLIT_EDGES = 32 + 8 × H + 2 × T`, with these additions:
- **Expand** counts the source by its byte width under the v5 transfer rule. That width is exactly `ceil((s + W') / 8)`, where `W'` is the clipped width and `s` is the number of columns clipped from the left, modulo 8 (*ruling* B-R6). Unclipped it is `ceil(W / 8)`. See [peripherals v11](../../spec/devices/mmio-v11.md#expand).
- **Line** uses H = 0 and walks every Bresenham step, with no computation of where the line enters the clip (*ruling* B-R8). An undrawn step costs 1 edge and a drawn pixel one destination transfer, so BLIT_EDGES = 32 + U + 2P in replace mode and 32 + U + 4P in a logic mode, where U counts the undrawn steps and P the drawn pixels. A line whose bounding box misses the destination is a zero-edge no-op. The worst case, 68,640 edges, is far below the maximum. The exact steps are in [peripherals v11](../../spec/devices/mmio-v11.md#line).
- **A logic mode other than replace** counts every destination transfer twice, once to read and once to write.

### 3. The queue

A queue is a chain of 12-word descriptors in graphics scratch. Each descriptor holds:

| Word | Field |
| --- | --- |
| 0 | SRC |
| 1 | DST |
| 2 | SRC_XY |
| 3 | DST_XY |
| 4 | SRC_STRIDE |
| 5 | DST_STRIDE |
| 6 | SIZE |
| 7 | COLOR |
| 8 | MODE |
| 9 | END_XY |
| 10 | START operation, 1–5 |
| 11 | Address of the next descriptor, or 0 for the end |

**Running a queue.**
- A BLIT_QUEUE write starts it at once if the Blitter is idle. If the Blitter is busy, the write records result 1 in BLIT_QUEUE_STATUS and starts nothing. An address that is not a word-aligned scratch address with room for the whole descriptor is refused as a bad value.
- With BLIT_QUEUE_CONTROL bit 0 set, the next accepted write instead waits for the next vertical blank, and the bit clears as that queue starts waiting, so a later write starts at once unless software sets the bit again (*ruling* B-R19). The flip is serviced first, so a queue can draw the next frame into the newly free draw page without the CPU.
- **The fetch** (*ruling* B-R2', replacing B-R2). The Blitter reads the 12 descriptor words in order as 24 16-bit halves at 2 edges each, half `h` in the tick of fetch edge `2h + 1`. Fetch edge 0 is the write's edge, the vertical-blank edge, or the edge after the previous entry retires. A CPU write to a half takes effect only if it lands no later than that half's read edge, bus before tick. There is no descriptor lock, and only the running entry's locks apply.
- On the last fetch edge, each entry is admitted under the START rules, and its BLIT_EDGES is 48 plus the operation's edges. The operation then counts down, so the fetch's 48 edges are added to that entry's BLIT_EDGES.
- **Descriptors load the argument registers** (*ruling* B-R11). Words 0–9 are written into BLIT_SRC through BLIT_END_XY when the entry is admitted, and the CPU can read them back. They stay loaded after the queue ends.

**Ending a queue.**
- A refused entry stops the queue with its result in BLIT_QUEUE_STATUS. It costs no edges beyond its fetch.
- A descriptor that a register write would refuse is invalid: COLOR above 255, a reserved MODE bit, a START outside 1–5, or a next address that is neither 0 nor a descriptor address. It stops the queue with result 7 and loads nothing (*ruling* B-R11).
- Interrupt source 7 is raised once, when the queue ends or stops, not after every entry.
- GRAPHICS_RELEASE and task-end restore cancel a running or pending queue after the current entry retires. A waiting queue, or one between entries or in a fetch, ends at once.

**BUSY** (*rulings* B-R3 and B-R11). BLIT_STATUS BUSY and status bit 0 stay set from the accepted write to the queue's end, including while it waits for vertical blank and through every fetch, so `BlitWait` returns only at the queue's end. While a queue only waits, SUBMIT and flips are still allowed. The exact edges are in [peripherals v11](../../spec/devices/mmio-v11.md#queue).

The CPU writes descriptors with MOVEW ([ADR 0029](0029-fast-block-operations.md)). A whole frame's chrome, icons and copies then costs the CPU about 138 edges per entry, 12 words at about 11.5 edges each (measured in §7), and one interrupt.

**The Copper doesn't start blits** (*ruling*, keeping ADR 0017). The vertical-blank start covers the case that mattered on the Amiga, starting graphics work in step with the beam, without letting the Copper reach the Blitter.

### 4. Copper display targets and raster regions

The display Copper gains three targets, applied per raster row like the presentation targets:

| Target | Register |
| --- | --- |
| `005` | GLYPH_CONTROL |
| `006` | GLYPH_FONT |
| `007` | GLYPH_ORIGIN |
| `040–07F` | Raster region registers, as described below |

**What this enables:**
- a different font, cell size or pixel offset per band of rows, for example a large Friendly title bar over 8 × 16 panes, or a status line in a 16 × 16 font;
- the glyph plane turned off over a band, for a pixel area;
- smooth vertical scrolling of a full-width band.

**Raster regions**, which generalise the Amiga's per-row display pointers to rectangles (owner). There are 16 regions at `F005C200–F005C2FF`. Region i is 4 words at `F005C200 + 16 × i`, and all of them are latched at vertical blank:

| Word | Name | Fields |
| --- | --- | --- |
| 0 | REGION_ORIGIN | Screen X in bits 15:0 and Y in bits 31:16, unsigned |
| 1 | REGION_SIZE | Width in bits 15:0 and height in bits 31:16. A width or height of 0 disables the region |
| 2 | REGION_SOURCE | The framebuffer X and Y the region's top-left pixel comes from |
| 3 | REGION_SCROLL | X and Y offsets, each smaller than the region's width and height |

**Mapping a pixel.**
- For raster pixel (rx, ry), the lowest-numbered enabled region of 1 to 15 that contains it wins. Region 0 is the background: it applies only where none of regions 1 to 15 does (ruling B-R12).
- With `u = rx − X + scroll_x`, reduced by one width if it is at least the width, and v the same way down, the pixel comes from framebuffer pixel `(source_x + u, source_y + v)` of the page being shown.
- A pixel in no region shows the framebuffer as today.

**What it allows:**
- **Each region is a ring buffer.** A pane scrolls by changing its scroll word and drawing only the newly exposed rows or columns, side by side with other panes.
- **Split screens** and the Workbench drag, by giving regions different sources.

**Invalid regions.** A region whose scroll is not smaller than its size, or whose source rectangle passes the raster's edge, is disabled. So the hardware never needs a general modulo, only one compare and subtract per axis. The region is checked against its latched words at the start of the frame and again on any row where Copper moves change its words, after that row's moves. An invalid region stays disabled from that row until a later move makes it valid, or until the next frame (ruling B-R4). A raster switch is picked up at the start of a frame, when every region is checked against the new raster size. Every word value is accepted by the registers and the Copper, and the check depends on the raster size: region 0's reset source is invalid in the 640 × 480 raster, which then shows the framebuffer in place.

**Priority in practice.** Because region 0 is the background, panes go in regions 1 to 15 over the reset identity, and software never has to shrink region 0. The scene window's key test reads the raster as the regions show it, so key holes move with the region's image.

**Reset.** Region 0 covers 1024 × 768 with source and scroll 0, which is the identity, and regions 1 to 15 are disabled. Nothing changes until software uses them.

**Scope.** Regions apply to the raster only. The scene window and the glyph plane keep their own origins.

**Copper.** Display Copper targets `040–07F` reach region i, word j, as target `040 + 4i + j`. A list can therefore move a region's scroll per row, or reuse regions further down the screen.

**Full-screen programs.** When a program borrows the screen (ADR 0028 §3), the kernel:
- saves the lender's region table with the other display registers;
- resets the table to the identity, so the borrower starts with a plain raster in whichever resolution it picks;
- restores the lender's table when the screen returns.

The ADR 0028 rework in Plan G1 adds this, and the 256 bytes join the lend save.

Display palette targets (`100–1FF`) already give a different palette per row. The themes can use them for title-bar gradients and for more than 256 colours down the screen.

### 5. Why two Copper lists, and windowed scenes

The two lists belong to two different pictures, latched at two different times:
- **The scene list** changes scene registers per scene row while the sprite and tile engine renders, for parallax, affine and raster effects inside the game image. It is latched at SUBMIT, so it follows the game's own frame rate.
- **The display list** changes presentation, palette and, after this ADR, glyph and raster-scroll registers per raster row. It is latched at vertical blank, so it follows the screen.

A game's effects therefore stay inside its image, and the screen's effects stay on the screen.

This split already gives windowed scenes. The sprite and tile engine is separate from the raster ([peripherals v4](../../spec/devices/mmio-v4.md#presentation-and-composition)):
- it renders a scene of up to 640 × 480 into its own private buffers;
- composition places that scene anywhere on the 1024 × 768 raster through PRESENT_ORIGIN, at 1× or 2×;
- it is clipped by the PRESENT_CLIP rectangle and shown only where the raster pixel equals PRESENT_KEY, so overlapping panels cover it.

A 640 × 480 game can therefore run in any 1024 × 768 area. The gap is ownership, not hardware. Graphics belongs to one task as a whole, so a game in a pane needs a **scene lease**: the GUI keeps the raster, the presentation registers and the display list, and lends the scene engine to the pane's program, meaning:
- the scene registers;
- tiles, maps and sprites;
- the scene palette;
- the scene list.

That lease, and who may use the Blitter while it is held, belongs to the GUI kernel work, ADR 0028 and Plan G1 (*ruling*: decided there, not here).

### 6. FPGA cost

| Part | Cost |
| --- | --- |
| Logic modes | A read before each write in the destination path, and a 2-bit function unit |
| Expand | A bit-select multiplexer and two colour registers in front of the write path |
| Line | A Bresenham stepper: two error adders and a comparator |
| Queue | A small descriptor-fetch state machine reading scratch through the Blitter's existing port |
| Copper targets | 67 more register destinations in the display list's decoder: the three glyph registers and the 64 region words |
| Raster regions | 16 rectangle comparisons per pixel, a priority encoder, and one subtract-on-overflow and add per axis on the scanout address. That is comfortable at a 65 MHz pixel clock on a Cyclone V |

None of this adds a bus master or a new memory port.

**The memory side.** The table costs the logic only. Two access patterns are new for the graphics memory, and the timing model keeps them at the ruled edges until they are measured on the board:
- **Line pixels** are scattered byte accesses, a read-modify-write each in a logic mode. A Y-major line touches a new 1 KiB framebuffer row on every pixel, so on DDR3 most of them are row misses, unlike the sequential transfers the 2-edge figure comes from.
- **Regions** split the scanout of a raster row into segments: up to about 33, two per covering region for the wrap plus the gaps, each from a different framebuffer row.

Both join the owner's measurement list for idle bus edges and DMA.

### 7. Software

- **Versions:**
  - peripherals v11 carries the register page, the operations, the queue and the Copper targets;
  - snapshot format v15 adds the new registers and queue state.
- **LIBGFX gains:**
  - `gfx_blit_mode`, which sets the logic mode;
  - `gfx_line`, which uses hardware lines in buffered 1024 sessions;
  - `gfx_expand`, for 1-bit images at any pixel position;
  - `gfx_queue_begin`, `gfx_queue_add` and `gfx_queue_submit(flags)`. Flag `CONS32_GFX_AT_VBLANK` is the vertical-blank start.

  These are plain C over the registers. `BlitWait` from ADR 0030 waits for a queue's end.
- **The logic mode applies on every LIBGFX path** (*ruling* B-R18). Where the CPU draws instead of the Blitter, in direct sessions, for outline rectangles and for lines the Blitter cannot take, it reads and rewrites each destination byte through the same function, so a call's result never depends on which path draws it. XOR rubber-banding in a clipped pane relies on this.
- **LIBGFX also gains** `gfx_region_set(index, const Cons32GfxRegion *r)` and display-list helpers for the new targets.
- **Measuring.** `make bench-video` adds Blitter v2 cases: a full-page expand, 1,000 lines, and a queue of 200 icon blits, each with its Blitter edges and the CPU edges spent issuing it. It is a measurement and never a test.

  **Measured** on 2026-11-29 ([perf-log](../research/perf-log.md)), with a hand-packed native program issuing the work:

  | Case | Blitter edges | CPU edges issuing |
  | --- | ---: | ---: |
  | Full-page expand | 890,912 | 132 |
  | 1,000 lines, one queue | 149,334 | 138,425 |
  | 200 icon copies, 32 × 32, one queue | 476,800 | 27,725 |

  A queue entry costs the CPU about 138 edges, one MOVEW of 12 descriptor words at about 11.5 edges a word. That is still small beside an icon copy's 2,384 Blitter edges, but for short lines the issuing cost is close to the drawing cost, so lines pay off only when they are long or when the CPU has other work. A compose with four remapped regions took 767 µs against 735 µs for the identity table, about 4 % more.

## Consequences

- **More work leaves the CPU.** The GUI can draw its chrome, icons and pixel-pane frames as one queued batch per frame, and lines and 1-bit art no longer cost CPU time.
- **The register page doubles.** The snapshot grows by the new registers and the queue state.
- **The board assumption is now explicit.** A board with one memory device for main RAM and graphics loses the parallelism.

## Open items

- Span fill for polygons, a list of `y, x0, x1` spans. It is deferred (*ruling* B-R17), and the plan's optional Task 7 was skipped: `gfx_buffered_bands` already fills spans with the Blitter, and the queue can batch them.
- The bus arbiter, which would let devices read main RAM.
- Copper commands that start blits, if the vertical-blank queue start proves too coarse.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
