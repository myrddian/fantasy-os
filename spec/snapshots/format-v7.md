<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v7

Format v7 extends [v6](format-v6.md) with the [peripherals v4](../devices/mmio-v4.md) graphics block. The header is `43 33 32 53 07 00 00 00`, and the device payload begins at the inherited file offset 16,952,712. The total is 29,512,840 bytes. Restore rejects other container versions.

## Device payload v4

The graphics block is appended after sample RAM, so every [v3 payload offset](format-v6.md#device-payload-v3) is inherited. General register words 22 and 23, IRQ PENDING and ENABLE, now admit values through `7F`. The existing validation rules apply with the widened mask. `CONS32_DEVICE_BYTES` grows from 10,821,120 to **12,560,128**.

| Payload offset | Bytes | Contents |
| --- | --- | --- |
| 10,821,120 | 256 | Video words, 64 little-endian u32 |
| 10,821,376 | 786,432 | 1024 × 768 framebuffer |
| 11,607,808 | 262,144 | Tile RAM |
| 11,869,952 | 65,536 | BG0 map, then BG1 map |
| 11,935,488 | 8,192 | Sprite table |
| 11,943,680 | 2,048 | Scene palette: working copy, then display copy |
| 11,945,728 | 614,400 | Scene buffers 0 and 1, each with a 640-byte stride |

The graphics block is 1,739,008 bytes.

| Video word | Field |
| --- | --- |
| 0–17 | Working RASTER, SCENE_SIZE, BACKDROP, BG0_CONTROL, BG0_SCROLL, BG1_CONTROL, BG1_SCROLL, BG1 PA–PD, REF_X, REF_Y, PRESENT_CONTROL, PRESENT_ORIGIN, CLIP_ORIGIN, CLIP_SIZE, KEY |
| 18–22 | Display copies of PRESENT_CONTROL, PRESENT_ORIGIN, CLIP_ORIGIN, CLIP_SIZE and KEY |
| 23 | Render state, 0–2 |
| 24 | Busy edges remaining |
| 25 | Frame accumulator |
| 26, 27 | FRAME, PUBLISHED |
| 28 | Front buffer, 0 or 1 |
| 29–31 | SPRITE_RESULT, SPRITE_SAMPLES, RENDER_EDGES |
| 32 | Scene size of the back buffer, recorded at submit |
| 33 | Scene size of the front buffer, set at publish |
| 34 | Dropped flag (STATUS bit 2) |
| 35–63 | Reserved, zero |

## Restore validation

Every working and display register must satisfy the write rules in [peripherals v4](../devices/mmio-v4.md#video-registers). In addition:

- the state must be ≤ 2;
- the state is busy exactly when 1 ≤ remaining ≤ RENDER_EDGES ≤ 175,616, and remaining is 0 when idle or ready;
- the accumulator is below 16,000,000;
- the front buffer is ≤ 1;
- SPRITE_RESULT has drawn and dropped counts in bits 7:0 and 23:16 respectively, with all other bits zero and drawn + dropped ≤ 128;
- SPRITE_SAMPLES ≤ 393,216;
- RENDER_EDGES is 0 or 512–175,616;
- the recorded scene sizes are valid SCENE_SIZE values;
- the dropped flag is 0 or 1;
- the reserved words are zero.

Every byte pattern is valid in the framebuffers, VRAM, sprite table, palettes and scene buffers.

**A scene in progress** is either guest writes not yet submitted, which are ordinary VRAM and register state, or a render that is busy or ready. In the second case the back buffer already holds the result, and the state, remaining count and recorded sizes determine the publish edge. A restored machine therefore publishes the same scene on the same edge as an uninterrupted run. The model renders at submit, so there is never a partial buffer to restore.

Superseded by [format v8](format-v8.md), which adds the peripherals v5 video state.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
