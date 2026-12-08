<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v8

Format v8 extends [v7](format-v7.md) with the [peripherals v5](../devices/mmio-v5.md) video state.
The header is `43 33 32 53 08 00 00 00`. The device payload starts at file offset 16,952,712.
The file is **31,996,168** bytes. Restore rejects other container versions.

## Device payload v5

Offsets through the v4 graphics block are inherited. `CONS32_DEVICE_BYTES` grows to 15,043,456.
The interrupt controller and its mask remain as in v7.

| Payload offset | Bytes | Contents |
| --- | --- | --- |
| 12,560,128 | 128 | Copper, buffered raster and Blitter words, 32 little-endian u32 |
| 12,560,256 | 1,024 | Display Copper's vertical-blank base raster palette |
| 12,561,280 | 8,192 | Scene Copper bank 0 |
| 12,569,472 | 8,192 | Scene Copper bank 1 |
| 12,577,664 | 8,192 | Display Copper bank 0 |
| 12,585,856 | 8,192 | Display Copper bank 1 |
| 12,594,048 | 262,144 | Scratch RAM |
| 12,856,192 | 307,200 | 640 × 480 private raster page 0 |
| 13,163,392 | 307,200 | 640 × 480 private raster page 1 |
| 13,470,592 | 786,432 | 1024 × 768 private raster page 0 |
| 14,257,024 | 786,432 | 1024 × 768 private raster page 1 |

| Word | Field |
| --- | --- |
| 0, 1 | Working SCENE_COPPER, DISPLAY_COPPER |
| 2 | Scene bad-list flag and index in their status positions |
| 3, 4 | Effective display selection, display bad-list flag and index |
| 5 | Effective scene selection |
| 6, 7 | Requested buffered modes, active buffered modes |
| 8, 9 | Front-page indices, pending flips, each unshifted in bits 1:0 |
| 10, 11 | 640 × 480 and 1024 × 768 published flip counts |
| 12–19 | BLIT_SRC, BLIT_DST, BLIT_SRC_XY, BLIT_DST_XY, BLIT_SRC_STRIDE, BLIT_DST_STRIDE, BLIT_SIZE, BLIT_COLOR |
| 20 | Last START result code in bits 3:0 |
| 21, 22 | BLIT_EDGES, BLIT_REMAINING |
| 23, 24 | Active source and destination physical surface IDs |
| 25, 26 | Active source and destination first-row byte offsets within those surfaces |
| 27, 28 | Active source and destination byte strides |
| 29 | Active clipped width and height in BLIT_SIZE encoding |
| 30 | Active operation in bits 1:0 and colour in bits 15:8 |
| 31 | Reserved, zero |

| Surface ID | Physical store |
| --- | --- |
| 0 | Absent source for fill |
| 1 | Direct 640 × 480 framebuffer |
| 2, 3 | Private 640 × 480 pages 0 and 1 |
| 4 | Direct 1024 × 768 framebuffer |
| 5, 6 | Private 1024 × 768 pages 0 and 1 |
| 7 | Tile RAM |
| 8, 9 | BG0 and BG1 map RAM |
| 10 | Scratch RAM |

The C reference model applies the admitted byte operation at START to the full destination
rectangle. An active Blitter therefore stores a completed value and the countdown that determines
when the lock lifts. The physical surface IDs continue identifying the original operands across
buffered-mode changes. An active scene already has a complete back buffer. A display Copper
snapshot holds the selected bank and base state for the entire frame. The line cursor and
overrides are derived afresh on composition.

## Restore validation

Apply the v7 checks with these additions and amendments:

- The maximum RENDER_EDGES is 177,663, and the matching busy range is widened.
- New working register words obey the write masks. Working Blitter operands can contain
  incomplete or invalid geometry. BLIT_COLOR fits in one byte.
- Effective Copper selects are 0, 1 or 3. A bad-list word is zero, or the bit 8 flag plus an
  index in bits 25:16. Nonzero effective selection and a bad flag in the same domain are
  mutually exclusive. A nonzero effective display bank must be a valid list. The same applies
  to a nonzero effective scene bank while the renderer is busy. Once a render becomes ready,
  its last selection is diagnostic and the bank can change.
- Buffered mode, front and pending words fit in two bits. A pending flip requires that raster to
  be active. The private front index is retained even for an inactive raster. The mode request
  may differ from the active mode until the next vertical blank.
- A START result is 0 through 6. BLIT_EDGES is zero, or is at least 42 and at most 1,579,040.
  Idle Blitter state has zero remaining edges and zero words 23–30.
- Active Blitter state has a valid operation, clipped dimensions, physical operands, stride,
  region bounds and overlap, with no reserved bits. An active framebuffer operand has a row
  stride equal to its raster width, and every row stays within the physical raster width and
  height. A private operand names its raster's draw page even if that mode was disabled after
  admission. Fill requires source ID, offset and stride all zero. The resolved descriptor's exact cost equals
  BLIT_EDGES and `1 ≤ BLIT_REMAINING ≤ BLIT_EDGES`. The scene renderer cannot be busy.
- Reserved words are zero.

Scratch, raster, palette and inactive Copper memory can contain arbitrary byte patterns.
Validation precedes installation of restored machine state.

Superseded by [format v9](format-v9.md), which records the RAM size; restore still accepts v8 at 16 MiB.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
