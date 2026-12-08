<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v10

Peripherals v10 extends [v9](mmio-v9.md) with a glyph plane, a hardware text layer over the 1024 × 768 raster ([ADR 0030](../../docs/adr/0030-glyph-plane.md)). The scanout draws cells from a cell map and glyph RAM, so the CPU never draws glyphs. [Bus memory v7](../bus/memory-v7.md) maps the two memories. It also adds a Blitter completion interrupt and turns the Blitter's operand locks into waits ([Blitter signalling](#blitter-signalling)). Every other device, raster 0 and the [v2 text plane](mmio-v2.md#text-mode) keep their v9 contract. [Peripherals v11](mmio-v11.md) adds the Blitter v2 register page and destination logic modes, which change the Blitter's timing for modes other than replace.

## Memory

| Range | Bytes | Contents |
| --- | ---: | --- |
| `F02A0000–F02ABFFF` | 49,152 | Glyph map: 128 columns × 96 rows of 32-bit little-endian cells, row-major, stride 512 bytes |
| `F02B0000–F02B7FFF` | 32,768 | Glyph RAM: 1-bit glyph rows, bit 7 leftmost |

Both are ordinary memory in the graphics window. They take one wait edge, as the rest of the window does, and any of the four byte lanes. No lock applies to either: a write is visible to the scanout from the next pixel it reads, as for text RAM. Cell (cx, cy) is the word at `F02A0000 + 512 × cy + 4 × cx`.

**A cell:**

| Bits | Field |
| --- | --- |
| 11:0 | Glyph number, added to GLYPH_FONT |
| 19:12 | Foreground raster palette index |
| 27:20 | Background raster palette index |
| 28 | Background transparent: clear glyph pixels show what is below |
| 31:29 | Reserved, written as zero. The map stores them, and the scanout ignores them |

**Glyphs.** A glyph is H bytes for an 8-pixel-wide cell, one byte per row, or 2H bytes for a 16-pixel-wide cell, two bytes per row with the left byte first. Glyph number g of a cell starts at byte `((GLYPH_FONT + g) × glyph bytes) mod 32,768` of glyph RAM. The glyph sizes, 8, 16 and 32 bytes, divide 32,768, so the wrap never splits a glyph. For example GLYPH_FONT 2,047 and glyph 5 at 8 × 16 start at byte 64.

## Registers

The glyph registers sit at the free video offsets `0F0–0F8` (`F005C0F0–F005C0F8`). They take aligned full-word accesses and are read and write. A read returns the working value last written. The scanout uses display copies that every vertical blank latches from the working values, as for the presentation registers of [v4](mmio-v4.md#presentation-and-composition). A write in the middle of a frame therefore changes nothing until the next vertical blank. Offset `0FC` stays unassigned.

| Offset | Name | Fields | Reset |
| --- | --- | --- | --- |
| `0F0` | GLYPH_CONTROL | Bit 0 enable. Bits 2:1 cell size: 0 for 8 × 16, 1 for 8 × 8, 2 for 16 × 16. Bits 31:3 reserved | 0 |
| `0F4` | GLYPH_FONT | Glyph RAM base in glyphs, bits 11:0. Bits 31:12 reserved | 0 |
| `0F8` | GLYPH_ORIGIN | Signed X in bits 15:0 and signed Y in bits 31:16, in raster pixels: where cell (0, 0) is drawn | 0 |

A GLYPH_CONTROL write with cell size 3 or a reserved bit set, and a GLYPH_FONT write with a reserved bit set, change nothing and return ERROR. Every GLYPH_ORIGIN value is legal.

**The grid.** It is 128 × 48 cells at 8 × 16, 128 × 96 at 8 × 8 and 64 × 48 at 16 × 16. At 16 × 16, map columns 64–127 are not shown. The grid covers `[OX, OX + 1024) × [OY, OY + 768)` for GLYPH_ORIGIN (OX, OY). A pixel outside the 1024 × 768 raster is never drawn, and nothing wraps to the other side. Pixels outside the grid keep what is below.

## Refusals

Under the native v5.1 profile these rows extend the [v7 refusal table](mmio-v7.md). The legacy profile observes ERROR on each, as for the other video registers.

| Device and rejection condition | Reason |
| --- | --- |
| GLYPH_CONTROL, GLYPH_FONT or GLYPH_ORIGIN access with a proper partial lane mask | Width |
| GLYPH_CONTROL write with cell size 3 or any of bits 31:3 set | Value |
| GLYPH_FONT write with any of bits 31:12 set | Value |

All three registers are read and write, so no Direction refusal applies to them. The glyph map and glyph RAM accept every aligned access with a legal lane mask. Offset `0FC` and the gaps `F02AC000–F02AFFFF` and `F02B8000–F02FFFFF` are unmapped and return ERROR in both profiles.

## Composition

This adds a step to [v4 composition](mmio-v4.md#presentation-and-composition), as a step 4. In raster 1 it follows step 2, and step 3 applies only to raster 0. It uses the display copies throughout:

4. In raster 1, when the latched GLYPH_CONTROL has the enable bit set, draw the glyph plane on top. For raster pixel (rx, ry), let `px = rx − OX` and `py = ry − OY`. If either is negative, or the pixel lies outside the grid, the pixel keeps the raster and scene result. Otherwise cell `(cx, cy) = (px / W, py / H)` and glyph position `(gx, gy) = (px mod W, py mod H)` for cell width W and height H. Glyph bit gx of row gy, counted from the most significant bit of the row's 8 or 16 bits:
   - a set bit takes the cell's foreground entry of the raster palette;
   - a clear bit takes the background entry, or, when bit 28 is set, keeps the raster and scene pixel below.

The palette entries are those in force for that row, after any display Copper palette moves. The glyph plane has no cursor: software draws one by changing a cell's colours. In raster 0 the glyph plane is never drawn, whatever GLYPH_CONTROL holds, and step 3 keeps the v2 text plane.

**The scanout.** The model describes a block-RAM scanout. On each raster row, for each cell of the grid that row crosses, it makes one map read and one glyph-row read, then shifts out W pixels. While the latched enable bit is clear it makes no reads at all.

## Blitter signalling

This section changes the [v5 Blitter](mmio-v5.md#admission-and-timing) and the [v4 interrupt controller](mmio-v4.md) as [ADR 0030 §6](../../docs/adr/0030-glyph-plane.md#6-blitter-signalling) decides.

**A completion interrupt.**
- Interrupt source bit 7, BLIT, is set in the video tick of the edge on which an accepted blit retires: edge `start + BLIT_EDGES − 1`, or the START edge itself for an empty operation. A START that BLIT_STATUS reports as rejected sets nothing.
- PENDING, ENABLE and ACK widen to 8 bits, so IRQ_MASK becomes `FF`. Bits 31:8 of PENDING and ENABLE read zero, and ENABLE and ACK ignore bits 31:8 of a write. Every other source keeps its v4 rules, and the IRQ level is still the nonzero test of PENDING & ENABLE after the device tick.
- Guest headers name the bit `CONS32_IRQ_BLIT` (`0x80`).

For example, a 64 × 64 copy from scratch with stride 64 into a draw page has BLIT_EDGES 8,736. With START on edge s, PENDING bit 7 is clear after the tick of edge s + 8,734 and set after the tick of edge s + 8,735, which is also the tick that makes BLIT_REMAINING zero.

**Waits instead of errors.**
- While a blit is active, an access that v5 answers with ERROR because of a Blitter operand lock instead waits. These are CPU writes to the blit's physical source surface, and CPU reads and writes to its physical destination, in every CPU window that resolves to that surface.
- The device holds READY low for that access on every edge before the edge after the blit retires. On that edge the lock is gone (the locks remain in effect for the bus transaction of the completion edge, as in [v5 ordering](mmio-v5.md#same-edge-ordering-and-reset)), and the access completes with the behaviour it would have had on an idle Blitter: it reads or writes, or it meets another rule below.
- The wait is the lock comparison the device already makes, answering not ready instead of ERROR. The CPU keeps the access latched with its wait count rising, as for any other not-ready reply.

**A Blitter wait is not a refusal.** The v7 refusal row "Blitter source write or destination read/write during a blit, Locked" no longer applies, in either profile. A STORE, a LOAD, or a block or rectangle operation such as MOVEW or MOVER whose access meets a Blitter lock simply stalls on that access: no refusal is flagged, no fault is latched and no trap is taken. The [native v6](../isa/native-v6.md) block and rectangle refusal rules therefore never see a Blitter lock.

**Locks that keep their v5 behaviour.** These are not the Blitter's, and they still answer at once with the v7 refusal, or ERROR under the legacy profile:
- a draw page sealed by an accepted flip (Sealed);
- tile and map RAM while the scene renderer is busy (Locked);
- the active scene and display Copper banks (Locked).

A write to a sealed draw page that is also the active blit's destination therefore waits for the blit and then meets the seal, unless a vertical blank on the completion edge has serviced the flip. A START or SUBMIT while the Blitter is busy still returns its v5 and v7 result: START reports result 1 in BLIT_STATUS, and SUBMIT is refused with Busy.

**Interrupt latency.** A waiting access is one stalled microword, and the CPU takes interrupts only at native boundaries, so the worst interrupt delay grows by the blit's remaining edges, up to 1,579,040 for a full-page copy, or 2,365,472 in a [v11 logic mode](mmio-v11.md#logic-modes). Software that must bound it splits a blit into bands, as LIBGFX does ([ADR 0030 §6](../../docs/adr/0030-glyph-plane.md#6-blitter-signalling)).

## Reset

Reset clears the three registers and their display copies and fills the map with zero. Glyph RAM bytes 0–4,095, glyphs 0–255 at 8 × 16, hold a copy of the boot font, the same bytes [Font RAM](mmio-v2.md#text-mode) holds at reset, and the rest of glyph RAM is zero. So enabling the plane with the reset values shows blank cells over the raster, and `65` in a cell with a foreground set shows `A`. Reset does not copy a font that software later loads into Font RAM.

## Device state

The device state array grows by 81,920 bytes: the map at `CONS32_GLYPH_MAP_OFFSET` (40,209,280) and glyph RAM at `CONS32_GLYPH_RAM_OFFSET` (40,258,432), so `CONS32_DEVICE_BYTES` is 40,291,200. The working and display copies of the three registers are video words 35–40. State validation refuses a stored GLYPH_CONTROL or GLYPH_FONT, working or display, that a bus write would refuse.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
