# 0030 · A glyph plane for the 1024 × 768 raster

**Status:** Proposed. The owner chose on 2026-11-29 to add text to graphics "like sprites": the hardware draws cells from glyphs at a location the program points it at. Items marked *ruling* were decided by the writer and are open to the owner's correction.

## Context

The text plane is shown only in raster 0, at 640 × 480 ([peripherals v4](../../spec/devices/mmio-v4.md#presentation-and-composition)). In raster 1, at 1024 × 768, every character must be drawn into the framebuffer:

- **By the Blitter,** from a colour atlas in scratch. That is about 550 edges per 8 × 16 glyph, and about 3 million edges, 0.2 s, for a full 128 × 48 screen.
- **By the CPU.** Even after [ADR 0029](0029-fast-block-operations.md), expanding a glyph's 128 bytes costs several hundred edges.

At 16 MHz a frame is 266,666 edges, so a GUI shell built of text panes cannot keep up. Neither did the Amiga or the Lisp machines have to: their screens used 1 or a few bits per pixel and their blitters read main memory. The C64, the NES and arcade boards solved the same problem with character maps that the scanout draws. That is the shape chosen here.

The design must be buildable on the MiSTer-class FPGA reference (DE10-Nano, Cyclone V, [FPGA notes](../fpga-and-verification.md)), where today's text plane is two small block RAMs read by the scanout.

## Decision

### 1. Memory

Two new ranges sit in the unassigned part of the graphics window (`F02A0000–F02FFFFF` in [bus memory v4](../../spec/bus/memory-v4.md)). Both take one wait edge, as the rest of the window does, and all four byte lanes.

| Range | Bytes | Contents |
| --- | ---: | --- |
| `F02A0000–F02ABFFF` | 49,152 | Glyph map: 128 columns × 96 rows of 32-bit cells, row-major, stride 512 bytes |
| `F02B0000–F02B7FFF` | 32,768 | Glyph RAM: 1-bit glyph rows, bit 7 leftmost |

**A cell:**

| Bits | Field |
| --- | --- |
| 11:0 | Glyph number, added to GLYPH_FONT |
| 19:12 | Foreground raster palette index |
| 27:20 | Background raster palette index |
| 28 | Background transparent: clear glyph pixels show what is below |
| 31:29 | Reserved, written as zero (*ruling*: kept for a later 2-bit-per-pixel glyph) |

**Glyphs.**
- A glyph is H bytes for an 8-pixel-wide cell, or 2H bytes for a 16-pixel-wide cell, with two bytes per row, left byte first.
- An 8 × 16 glyph is 16 bytes, so glyph RAM holds 2,048 of them; a 16 × 16 glyph is 32 bytes, so 1,024.
- Glyph number g of cell height H starts at byte `(GLYPH_FONT + g) × glyph bytes`, modulo 32,768.

**At reset,** glyphs 0 to 255 of glyph RAM hold the boot 8 × 16 font, a copy of Font RAM, and the map is all zero. So enabling the plane with the reset values shows blank cells over the raster, and `65` in a cell with a foreground set shows `A`.

### 2. Registers

These go at the free video offsets `0F0–0F8` (`F005C0F0–F005C0F8`). All are latched at vertical blank like the presentation registers.

| Offset | Name | Fields | Reset |
| --- | --- | --- | --- |
| `0F0` | GLYPH_CONTROL | Bit 0 enable. Bits 2:1 cell size: 0 for 8 × 16, 1 for 8 × 8, 2 for 16 × 16 | 0 |
| `0F4` | GLYPH_FONT | Glyph RAM base, in glyphs, bits 11:0 ("point it at a location") | 0 |
| `0F8` | GLYPH_ORIGIN | Signed X bits 15:0 and Y bits 31:16 in raster pixels, where cell (0, 0) is drawn | 0 |

**The grid.** It is 128 × 48 cells at 8 × 16, 128 × 96 at 8 × 8 and 64 × 48 at 16 × 16. A cell outside the 1024 × 768 raster is not drawn.

**Panes.** GLYPH_ORIGIN lets the whole grid move by pixels, for smooth scroll effects. Panes don't use it; they move their cells.

### 3. Composition

After step 2 of [peripherals v4 composition](../../spec/devices/mmio-v4.md#presentation-and-composition), and only in raster 1 with GLYPH_CONTROL enabled, the glyph plane is drawn on top. For the pixel at (rx, ry), let (cx, cy) be its cell and (gx, gy) its position in the cell.

- A set glyph bit takes the cell's foreground palette entry.
- A clear bit takes the background entry, or keeps the raster and scene pixel below when bit 28 is set.
- The glyph plane has no cursor. The GUI draws its cursor by changing a cell's colours (*ruling*).

**Raster 0 is unchanged.** Its text plane keeps the v2 rules.

### 4. FPGA cost

| Part | Cost |
| --- | --- |
| Block RAM | About 80 KiB in two RAMs that the bus writes and the scanout reads, against about 696 KiB of M10K on the Cyclone V in a DE10-Nano. It is the text plane's design, 10 times larger |
| Scanout bandwidth | One map word and one glyph row per 8 pixels, a 65 MHz pixel clock reading under 10 MHz from each RAM |
| Pipeline | A two-cell pipeline ahead of the pixel clock: the map read, then the glyph read |
| CPU and bus | No change. The plane is ordinary memory in the graphics window |

### 5. Software

- **Peripherals v10** carries the registers and composition, and **bus memory v7** the two ranges. **Snapshot format v14** stores the map, glyph RAM and the three registers.
- **Kernel.** The glyph plane belongs to the graphics owner, like the rest of the window. Task-end restore clears GLYPH_CONTROL with the other display registers, and the screen-lending save of ADR 0028 includes both ranges (80 KiB more).
- **LIBGFX** gains the following, as plain C over the registers:

  | Call | Effect |
  | --- | --- |
  | `gfx_glyphs(Cons32GfxGlyphs *config)` | Sets enable, cell size, font base and origin |
  | `gfx_glyph_cells(x, y, const uint32_t *cells, count)` | Writes a run of cells, using MOVEW through libc `memcpy` where it pays |
  | `gfx_glyph_load(first, const uint8_t *bits, count)` | Loads glyph bitmaps |

  A full 128 × 48 repaint from a RAM copy of the map is about 6,144 words, about 60,000 edges after ADR 0029, under a quarter of a frame.
- **MCP** gains `glyph_read`, which returns the cells of a rectangle of the map as text and colours, so tests can read a GUI screen.

## Consequences

- **The GUI's text panes become cheap.** The shell writes cells, the hardware draws them, and scrolling a pane is a `memmove` of its map rows.
- **Text stays on a cell grid.** Pixel-positioned text, inside pixel panes, still goes through LIBGFX drawing.
- **Fonts are 1 bit per pixel** with one foreground and one background per cell. The Friendly theme's larger font is a 16 × 16 glyph set, and multicolour icons need the framebuffer, or a later 2-bit glyph format in the reserved bits.
- **The two rasters use different text hardware:** the v2 text plane at 640 × 480 and the glyph plane at 1024 × 768. That keeps the v2 text plane, and every SHELL test, unchanged.

## Open items

- Whether the Blitter should read glyph RAM or main RAM, once ADR 0029's numbers are in.
- A 2-bit-per-pixel glyph format, in the reserved cell bits.
