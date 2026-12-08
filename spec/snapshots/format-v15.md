<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v15

Format v15 is [v14](format-v14.md) with Blitter v2 and the raster regions of
[peripherals v11](../devices/mmio-v11.md) ([ADR 0031](../../docs/adr/0031-blitter-v2.md)). The header
is `43 33 32 53 0F 00 00 00`. The CPU block keeps the v5 fields and v13 rules. The device payload
grows by 512 bytes at its end, and the parts before it keep their offsets. Let R be the RAM size in
bytes.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 0F 00 00 00` |
| 8 | 4 | R, little-endian u32 |
| 12 | 44,416 | CPU block v5, 5,552 little-endian u64 words, as in v13 |
| 44,428 | R | RAM bytes |
| 44,428 + R | 131,072 | ROM bytes |
| 175,500 + R | 40,291,712 | Device payload v9 |

The total is 40,467,212 + R bytes, 57,244,428 at 16 MiB.

## Device payload v9

Device payload v9 is the v8 payload of [format v14](format-v14.md#device-payload-v8), 40,291,200
bytes, followed by the raster region table:

| Payload offset | Length | Contents |
| --- | --- | --- |
| 40,291,200 | 256 | Working region words: region `i` word `j` at word `4i + j`, little-endian |
| 40,291,456 | 256 | Display copies, latched at the last vertical blank, in the same order |

Word `j` of a region is ORIGIN, SIZE, SOURCE or SCROLL for `j` = 0 to 3. Every value of every
region word is valid state, because whether a region shows is computed from its words on each row.

Inside the v8 part, these words take on meaning:

- **Blitter v2 registers.** Video words 41–59, at payload offsets 35,987,108–35,987,183, are
  reserved zero in v14. In v15 they hold, in order, BLIT_MODE, BLIT_END_XY, BLIT_QUEUE,
  BLIT_QUEUE_CONTROL, BLIT_QUEUE_STATUS exactly as it reads, the address of the descriptor being
  fetched or fetched next, the fetch edges completed (0–47), and the 12-word descriptor buffer.
  Video words 60–63 stay reserved zero.
- **The admitted operation.** The active-command word, video extension word 30 at payload offset
  37,726,072, holds the operation in bits 2:0 (1–5), the logic mode in bits 5:4, the colour in
  bits 15:8 and, for expand, the source bit shift in bits 18:16. For an active line, the active
  source word is zero and the active source offset and stride words hold the admitted start and
  end points.
- **BLIT_EDGES**, video extension word 21 at payload offset 37,726,036, is 0 or 34 to 2,365,520: a
  logic-mode operation counts each destination transfer twice, and a queue entry adds its 48 fetch
  edges.

Validation follows [peripherals v11](../devices/mmio-v11.md#reset-and-device-state). It refuses a
stored BLIT_MODE that a bus write would refuse, but it does not compare BLIT_MODE with the mode of
the admitted operation, since a write while a blit runs is legal and affects only the next START.
A snapshot taken in a descriptor fetch, between queue entries, during an entry or while a queue
waits for vertical blank restores that state and continues on the same edge, so the restored
machine finishes the queue with the same pixels, counts and interrupt edge.

## Restore

- R must be a valid RAM size and equal general register word 24, and the machine must have R bytes
  of RAM, as in [v11](format-v11.md#restore).
- **v14 files** have the 40,291,200-byte v8 payload and a total of 40,466,700 + R bytes. The reader
  refuses one whose video words 41–63 are not zero, whose active command has a bit outside
  bits 1:0 and 15:8 set or an operation above 3, or whose BLIT_EDGES is neither 0 nor 42 to
  1,579,040, since v14 refused all of them. It then appends the reset region table: region 0 at
  origin (0, 0), size 1024 × 768, source (0, 0) and scroll (0, 0), working and display, and
  regions 1–15 zero. The file thus loads with every new register, the queue and the regions at
  their reset state. The reader does not scan a stored display list for the Copper targets
  `005–007` and `040–07F`, which v14 refused; a list that names them is honoured after the load.
- **v13 and v12 files** keep loading as in [v14](format-v14.md#restore): their 40,209,280-byte
  payload must leave video words 35–63 zero and PENDING and ENABLE within bits 6:0, and must pass
  the v14 active-command and BLIT_EDGES checks above. The reader appends the reset glyph plane and
  the reset region table. A v12 CPU block keeps its [v13 restrictions](format-v13.md).
- Restore rejects every other container version and any file whose size does not match its
  version. It validates the whole converted payload before replacing the machine, and a rejected
  snapshot changes nothing.

## A note on interim files

During the Blitter v2 work the device array grew by the region table before this format was
defined, and files with a v14 header and the 40,291,712-byte payload were written by those
interim builds. They are not v14 files and this reader refuses them by their size. No release
wrote them.

## Notes

Checked once against a real v14 file. A worktree at 80dc2da, the last glyph-plane commit before Blitter v2, built `cons32-monitor`, `demo-copper-blitter.c32n` and `system.img`. Its monitor ran the demo for 300 vertical blanks and saved a v14 file of 57,243,916 bytes. The v15 monitor ran `cons32-monitor --restore v14.c32s --vblanks 3 --save v15.c32s --frame f.ppm`: it restored the file, ran on to blank 303 with the demo still publishing scenes, and wrote a v15 file of 57,244,428 bytes. That file holds video words 41–59 all zero and the reset region table, region 0's size word `03000400` in both copies and every other region word zero. This is a one-off check, not a test.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
