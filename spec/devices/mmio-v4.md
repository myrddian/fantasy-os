<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v4

Peripherals v4 extends [v3](mmio-v3.md) with the graphics device and vertical-blank interrupt defined by [ADR 0013](../../docs/adr/0013-graphics-device.md). [Bus memory v3](../bus/memory-v3.md) defines the addresses, lane rules and timing of graphics memory accesses.

## Raster modes

**RASTER** selects 0 (640 × 480, the reset value) or 1 (1024 × 768). Both framebuffers always exist and are always writable. RASTER only chooses which one presentation shows. Both use the raster palette at `F0050000`. RASTER takes effect immediately, like MODE.

- In raster 0, composition is framebuffer, then the scene window if enabled, then the text plane by MODE.
- In raster 1 the text plane is not shown. MODE, text RAM and font RAM keep their values and stay accessible.
- Pointer events (type 2) carry raster coordinates. The 10-bit fields already cover 0–1023 and 0–767.

## Video registers

The registers occupy `F005C000–F005C0FF` and take aligned full-word accesses. An unassigned offset, a wrong direction, an out-of-range value or a set reserved bit returns ERROR and changes nothing. "Latched" registers are copied to a display copy at every vertical blank, and composition reads only the display copies. Reads return the working value.

| Offset | Register | Access | Meaning | Reset |
| --- | --- | --- | --- | --- |
| `000` | STATUS | R | Bits 1:0 render state: 0 idle, 1 busy, 2 ready. Bit 2: the last render dropped sprites | 0 |
| `004` | SUBMIT | W | Write 1 to render the scene. ERROR unless idle or if the value is not 1 | — |
| `008` | FRAME | R | Vertical blanks since reset, modulo 2^32 | 0 |
| `00C` | PUBLISHED | R | Scenes published since reset, modulo 2^32 | 0 |
| `010` | RASTER | R/W | 0 or 1 | 0 |
| `014` | SCENE_SIZE | R/W | Width bits 9:0 (1–640), height bits 24:16 (1–480) | `01E00280` |
| `018` | BACKDROP | R/W | Scene palette index 0–255 | 0 |
| `01C` | SPRITE_RESULT | R | Last render: sprites drawn bits 7:0, sprites dropped bits 23:16 | 0 |
| `020` | SPRITE_SAMPLES | R | Last render: accepted sprite samples, 0–393,216 | 0 |
| `024` | RENDER_EDGES | R | Last render: its duration D in edges | 0 |
| `040` | BG0_CONTROL | R/W | [Background control](#backgrounds). The affine and wrap bits are ERROR on BG0 | 0 |
| `044` | BG0_SCROLL | R/W | X bits 15:0, Y bits 31:16, unsigned | 0 |
| `060` | BG1_CONTROL | R/W | Background control | 0 |
| `064` | BG1_SCROLL | R/W | As for BG0, used when BG1 is not affine | 0 |
| `068–074` | BG1_PA, PB, PC, PD | R/W | Signed 16.16 matrix, any 32-bit value | PA = PD = `00010000`, PB = PC = 0 |
| `078`, `07C` | BG1_REF_X, BG1_REF_Y | R/W | Signed 16.16 map coordinate of scene origin | 0 |
| `080` | PRESENT_CONTROL | R/W, latched | Bit 0 enable, bit 1 2× scale | 0 |
| `084` | PRESENT_ORIGIN | R/W, latched | Signed X bits 15:0 and Y bits 31:16 in raster pixels | 0 |
| `088` | PRESENT_CLIP_ORIGIN | R/W, latched | Signed X and Y | 0 |
| `08C` | PRESENT_CLIP_SIZE | R/W, latched | Unsigned width bits 15:0, height bits 31:16 | `03000400` |
| `090` | PRESENT_KEY | R/W, latched | Raster palette index 0–255 | 0 |

The scene palette is also latched: the working copy at `F0252000` is copied to the display palette at every vertical blank. The scene palette and the raster palette both reset to the RGB332 boot palette.

## Tiles and palette banks

A tile is 8 × 8 pixels at 4 bits per pixel, 32 bytes, row-major with 4 bytes per row. Pixel (x, y) is the byte at `32t + 4y + x/2`, in the low nibble for even x and the high nibble for odd x. Nibble 0 is transparent. Any other nibble n with palette bank b selects scene palette entry `16b + n`. Tile indices are 13 bits (0–8,191) and wrap modulo 8,192.

## Backgrounds

**Background control** (BGn_CONTROL):

| Bits | Field |
| --- | --- |
| 0 | Enable |
| 2:1 | Priority 0 (front) to 3 |
| 5:4 | Map width code: 0 = 32, 1 = 64 or 2 = 128 tiles. 3 is ERROR |
| 7:6 | Map height code, encoded the same way |
| 10:8 | Tile base block: tile indices start at `1024 × block` |
| 12 | Affine (BG1 only) |
| 13 | Wrap outside the map (BG1 affine only) |

Other bits must be zero. BG1 may set bit 13 only when bit 12 is set.

**Map entries** are little-endian 16-bit values at `2 × (my × map_width + mx)` in the layer's map RAM. Bits 9:0 hold the tile index within the block, bit 10 the horizontal flip, bit 11 the vertical flip and bits 15:12 the palette bank. The tile is `(1024 × block + (entry & 3FF)) mod 8192`. A flip mirrors the pixel within its tile: x becomes 7 − x, and y becomes 7 − y.

**Text layers** (BG0, and BG1 without affine) wrap. For scene pixel (dx, dy):

```text
sx = (dx + SCROLL_X) mod (8 × map_width)
sy = (dy + SCROLL_Y) mod (8 × map_height)
```

**The affine layer** (BG1 with bit 12) maps the center of each scene pixel through the matrix. The arithmetic is exact signed 64-bit, and `floor_div` rounds toward negative infinity:

```text
sx = floor_div(2 × REF_X + PA × (2dx + 1) + PB × (2dy + 1), 2^17)
sy = floor_div(2 × REF_Y + PC × (2dx + 1) + PD × (2dy + 1), 2^17)
```

With the reset matrix and REF = 0, (sx, sy) = (dx, dy) exactly. With wrap set, sx and sy are reduced modulo the map's pixel size into the non-negative range. Without wrap, a sample outside the map is transparent. Products stay below 2^50, so 64-bit arithmetic cannot overflow for any register values.

## Sprites

The sprite table holds 128 descriptors of 16 little-endian words. The table is RAM, so every bit pattern is valid. Reserved bits are ignored, and fields use a size − 1 encoding so no value is invalid.

| Word | Bits | Field |
| --- | --- | --- |
| 0 | 15:0, 31:16 | X, Y: signed scene position of the pivot |
| 1 | 15:0, 31:16 | PX, PY: signed pivot in source pixels |
| 2 | 12:0 | Tile base |
| 2 | 21:16 | Width in tiles − 1 (1–64) |
| 2 | 29:24 | Height in tiles − 1 (1–64) |
| 3 | 0 | Enable |
| 3 | 1 | Affine |
| 3 | 2, 3 | Horizontal flip, vertical flip |
| 3 | 5:4 | Priority 0–3 |
| 3 | 11:8 | Palette bank |
| 4–7 | | PA, PB, PC, PD: signed 16.16, used when affine |
| 8 | 15:0, 31:16 | Affine box left and top: signed offsets from (X, Y) |
| 9 | 10:0, 26:16 | Affine box width − 1 and height − 1 (1–2,048 each) |
| 10–15 | | Reserved |

**Source.** The sprite is a W × H grid of tiles laid out row-major from the tile base. Tile (tx, ty) is `(base + ty × W + tx) mod 8192`, and the source is 8W × 8H pixels, at most 512 × 512.

**Destination box.** The renderer examines only the samples in this box:

- A plain sprite's box is `[X − PX, X − PX + 8W) × [Y − PY, Y − PY + 8H)`.
- An affine sprite's box is `[X + left, X + left + width) × [Y + top, Y + top + height)`, taken from words 8 and 9.

The guest sizes the affine box to cover the transformed sprite. An explicit box keeps the cost known at submit without division or square roots.

**Sampling.** Each scene pixel (dx, dy) in the box ∩ viewport has ux = dx − X and uy = dy − Y. A plain sprite uses the identity matrix.

```text
sx = floor_div(PX × 2^17 + PA × (2ux + 1) + PB × (2uy + 1), 2^17)
sy = floor_div(PY × 2^17 + PC × (2ux + 1) + PD × (2uy + 1), 2^17)
```

- A sample outside `[0, 8W) × [0, 8H)` is transparent.
- Otherwise, a horizontal flip replaces sx with 8W − 1 − sx, and a vertical flip replaces sy with 8H − 1 − sy. Flips apply to plain and affine sprites alike.
- The pixel is nibble (sx mod 8, sy mod 8) of the tile at (sx / 8, sy / 8) in the sprite's palette bank.

For identity, sx = PX + ux exactly. A 90° matrix (PA = 0, PB = −65536, PC = 65536, PD = 0) maps (ux, uy) to (PX − 1 − uy, PY + ux), a pixel-exact rotation about the corner shared by pivot pixels.

## Layer priority and tie-breaking

The **viewport** is `[0, SCENE_W) × [0, SCENE_H)`. Each scene pixel takes the frontmost opaque candidate. Candidates are ordered by priority value, with 0 in front, and then by kind:

1. Sprites, with the lower descriptor index in front.
2. BG0.
3. BG1.

The backdrop, scene palette entry BACKDROP, lies behind everything. One valid implementation is painter's order: fill the backdrop; then for priority p from 3 down to 0, draw BG1 if its priority is p, then BG0, then the accepted sprites of priority p from the highest index to the lowest. Scene buffers store scene palette indices, and color is resolved at composition.

## Sprite budget

**Budget: 393,216 candidate samples per render.** That equals 1.28 full 640 × 480 screens, or six 256 × 256 sprites.

- **Cost.** A sprite's cost is the area of its box ∩ viewport, counting every examined sample whether transparent, overlapping or outside the source. A disabled sprite costs 0 and is neither drawn nor dropped. A sprite clipped completely costs 0 and is drawn.
- **Acceptance.** At submit, descriptors are walked in index order 0 → 127 with a running total. When an enabled sprite's cost would raise the total above 393,216, that sprite and every later enabled sprite are dropped. A sprite that reaches exactly 393,216 is accepted. Dropping whole sprites in index order means the frontmost sprites at each priority survive, and the outcome does not depend on drawing order.
- **Reporting.** SPRITE_RESULT reports the drawn and dropped counts, SPRITE_SAMPLES the accepted total and STATUS bit 2 whether any sprite was dropped.
- **The background budget** is fixed by construction: at most 2 × SCENE_W × SCENE_H samples, which is 614,400. It cannot overflow, so it needs no drop rule.
- A single sprite costs at most 640 × 480 = 307,200 after clipping, so a lone sprite always fits.

## Frame timing, submission and publication

- **Virtual frame clock.** Every device tick adds 60 to a frame accumulator. When it reaches 16,000,000, subtract 16,000,000 to complete a **vertical blank (VB)**. The first VB is on edge 266,667 after reset, and VBs are 266,666 or 266,667 edges apart. Exactly 60 VBs occur per 16,000,000 edges, which mirrors the sound clock.
- **Render duration.** With B = number of enabled backgrounds × SCENE_W × SCENE_H and S = accepted sprite samples, D = 512 + ⌈B / 8⌉ + ⌈S / 4⌉ edges. The worst case is 512 + 76,800 + 98,304 = **175,616 edges, 65.9 % of a frame**. That leaves at least 91,050 edges per frame to update tiles and maps.
- **Edge order.** Each edge evaluates the bus request, advances the CPU and then ticks the devices. The video tick runs after timers, disk and sound, and before the IRQ levels.

| Event | Edge and effect |
| --- | --- |
| SUBMIT accepted on edge e | The scene renders from the device state as it was before edge e: all earlier writes, and nothing written later. It goes into the back buffer, STATUS becomes busy, and the counters and RENDER_EDGES are updated. The model renders atomically inside this access; the hardware renders progressively. The results agree because tile and map RAM refuse writes while busy and the other inputs are latched at submit |
| Busy countdown | The tick of edge e counts as the first of D edges, as the disk counts its command edge. In the tick of edge e + D − 1, STATUS becomes ready |
| VB tick | (1) Copy the latched registers and the working scene palette to the display copies. (2) If ready, swap the front and back buffers, set the front size to the scene size recorded at submit, increment PUBLISHED and return to idle. (3) Increment FRAME. (4) Raise IRQ source 6 |
| Ready on a VB edge | The busy countdown runs before VB in the same tick, so a render that becomes ready on a VB edge publishes on that edge |
| Late render | A render still busy at a VB publishes at the next VB. The previous scene stays visible, and the guest sees FRAME advance without PUBLISHED |

**What a write affects:**

- Writes to tile RAM, map RAM, BG registers, SCENE_SIZE, BACKDROP and the sprite table affect the next SUBMIT.
- Writes to the presentation registers, PRESENT_KEY and the scene palette affect composition from the next VB.
- Writes to RASTER, the framebuffers, the raster palette and text take effect at once, as today.
- While busy, the sprite table, registers and palettes stay writable. The hardware latches the sprite table and registers at submit, so those writes go to the next scene.

**IRQ source 6, vertical blank.** It is set in the VB tick. PENDING, ENABLE and ACK widen to 7 bits (`IRQ_MASK` `7F`). A guest that writes all ones to ENABLE now also enables source 6. The IRQ level remains the nonzero test of PENDING & ENABLE after the device tick.

## Presentation and composition

The composition `cons32_video_compose` runs in C and is the only path that turns device state into RGB. The raster is R × R' (640 × 480 or 1024 × 768). Pixel (rx, ry) is computed as follows:

1. Start with the raster pixel: index i from the selected framebuffer, colored through the raster palette.
2. Replace it with the scene pixel when all of these hold, using display copies throughout:
   - presentation is enabled;
   - i = PRESENT_KEY;
   - (rx, ry) lies inside the clip rectangle `[CX, CX + CW) × [CY, CY + CH)`;
   - (rx, ry) lies inside the scene rectangle `[OX, OX + s × SCENE_W) × [OY, OY + s × SCENE_H)`, where s is 1 or 2.

   The scene pixel is `front[640 × ((ry − OY) / s) + (rx − OX) / s]`, colored through the display scene palette.
3. In raster 0, draw the text plane on top in MODE 1 or 2 exactly as [peripherals v2](../devices/mmio-v2.md#text-mode) defines. MODE 1 is opaque, so it hides the raster and the scene.

SCENE_W and SCENE_H in step 2 are the scene size **of the front buffer**. They are recorded at publish so that a SCENE_SIZE write for the next scene cannot distort the current one.

**Full-screen** is 640 × 480 at scale 1, or 320 × 240 at scale 2, with origin 0, the default clip and the key set to the color the raster is cleared to. **Occlusion** comes from the key. For example, a desktop can paint a scene window with the key index and use other indices for overlapping panels to cover that part of the scene.

## Reset and cold initialization

Machine reset is volatile, like the framebuffer:

- The 1024 × 768 framebuffer, tile RAM, maps, sprite table and both scene buffers are zeroed.
- Both scene palettes get the RGB332 boot palette. For index i, red is ⌊(i >> 5) × 255 / 7⌋, green is ⌊((i >> 2) & 7) × 255 / 7⌋ and blue is ⌊(i & 3) × 255 / 3⌋.
- The registers take their reset values. Render state is idle, the front buffer is 0 and the accumulator, FRAME and PUBLISHED are 0.

The block medium and sample RAM are still preserved.

Superseded by [peripherals v5](mmio-v5.md), which adds the Copper lists, buffered rasters and the Blitter.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
