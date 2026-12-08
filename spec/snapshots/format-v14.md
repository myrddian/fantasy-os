<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v14

Format v14 is [v13](format-v13.md) with the glyph plane of [peripherals v10](../devices/mmio-v10.md)
([ADR 0030](../../docs/adr/0030-glyph-plane.md)). The header is `43 33 32 53 0E 00 00 00`. The
CPU block keeps the v5 fields and v13 rules, including the interrupt-wait phase. The device
payload grows by 81,920 bytes at its end, and the parts before it are unchanged. Let R be the RAM
size in bytes.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 0E 00 00 00` |
| 8 | 4 | R, little-endian u32 |
| 12 | 44,416 | CPU block v5, 5,552 little-endian u64 words, as in v13 |
| 44,428 | R | RAM bytes |
| 44,428 + R | 131,072 | ROM bytes |
| 175,500 + R | 40,291,200 | Device payload v8 |

The total is 40,466,700 + R bytes, 57,243,916 at 16 MiB. These are the sizes of every v14 file.
Interim Blitter v2 builds wrote a v14 header over the 40,291,712-byte payload that
[format v15](format-v15.md) defines; those files are not v14 and do not load. Format v15 adds the
raster regions and Blitter v2, and its readers still accept v14.

## Device payload v8

Device payload v8 is the v13 payload, 40,209,280 bytes, followed by the glyph memory:

| Payload offset | Length | Contents |
| --- | --- | --- |
| 40,209,280 | 49,152 | Glyph map, 128 × 96 little-endian cell words, row stride 512 bytes |
| 40,258,432 | 32,768 | Glyph RAM |

Inside the v13 part, two groups of words take on meaning:

- **Glyph registers.** Video words 35–40, at payload offsets 35,987,084–35,987,107, are reserved
  zero in v13. In v14 they hold the working GLYPH_CONTROL, GLYPH_FONT and GLYPH_ORIGIN, then their
  display copies latched at the last vertical blank. Validation refuses a stored GLYPH_CONTROL or
  GLYPH_FONT, working or display, that a bus write would refuse.
- **Interrupt registers.** General register words 22 and 23, IRQ PENDING and ENABLE at payload
  offsets 33,872,152 and 33,872,156, hold 8 sources: bit 7 is BLIT. Bits 31:8 are zero.

A snapshot holds the whole device array, so a restore reproduces the composed frame byte for
byte, and the working registers latch on the next vertical blank exactly as they would have.

## Restore

- R must be a valid RAM size and equal general register word 24, and the machine must have R bytes
  of RAM, as in [v11](format-v11.md#restore).
- Readers also accept v13 and v12 snapshots, whose device payload is 40,209,280 bytes and whose
  total is 40,384,780 + R bytes. The reader refuses one whose video words 35–40 are not zero, or
  whose PENDING or ENABLE has a bit above bit 6 set, since v13 refused them. It then appends the
  reset glyph plane: a zero map, the boot font in glyphs 0–255, zero in the rest of glyph RAM,
  and zero registers and display copies. A v12 CPU block keeps its [v13 restrictions](format-v13.md).
- Restore rejects every other container version and any file whose size does not match its
  version. It validates the whole converted payload before replacing the machine, and a rejected
  snapshot changes nothing.

## The one behaviour change for v13 files

A v13 snapshot can stop the CPU on the bus edge of an access that the Blitter has locked: its bus
request is latched and its response not yet given. Under peripherals v9 that response was a
Locked refusal or ERROR. Under v10 the access waits until the edge after the blit retires, then
completes as it would on an idle Blitter ([Blitter signalling](../devices/mmio-v10.md#blitter-signalling)).
The reader loads such a file unchanged, and the machine follows the v10 rule. The file holds no
record of a response, so rewriting the CPU block to reproduce the v9 refusal would mean inventing
a device reply the hardware no longer makes. Every other v13 state resumes as it did.

## Notes

Checked once against a real v13 file. A worktree at 0449d36, the last commit before the glyph plane, built `cons32-monitor`, `demo-copper-blitter.c32n` and `system.img`. The monitor ran the demo for 300 vertical blanks and saved a file with `--save`: a v13 header, 57,161,996 bytes, with graphics running and IRQ ENABLE nonzero. The v14 monitor then ran `cons32-monitor --restore v13.c32s --vblanks 3 --save v14.c32s --frame f.ppm`. It restored the file, ran on from blank 300 to 303 with the demo still publishing scenes, and wrote a v14 file of 57,243,916 bytes. That file holds video words 35–40 all zero, a zero glyph map, the boot font in the first 4,096 bytes of glyph RAM, zero in the rest, and PENDING and ENABLE intact. This is a one-off check, not a test.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
