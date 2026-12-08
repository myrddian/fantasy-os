<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Synchronous memory bus v3

Bus memory v3 extends [v2](memory-v2.md) with a graphics window and adds video registers to the existing peripheral window as defined by [peripherals v4](../devices/mmio-v4.md).

| Range | Device | Wait edges before READY | Access edges |
| --- | --- | --- | --- |
| `F0000000–F005FFFF` | Peripherals (v2 and v3 devices, plus video registers at `F005C000`) | 0 | 2 |
| `F0100000–F02FFFFF` | **Graphics memory window** | **1** | **3** |

The graphics window takes one wait edge, like RAM, because every board places this memory in SDRAM or DDR. The legacy 640 × 480 framebuffer stays in the 0-wait peripheral window at `F0000000`, so the timing of existing programs is unchanged.

| Address | Bytes | Contents | Writable while rendering |
| --- | --- | --- | --- |
| `F0100000–F01BFFFF` | 786,432 | 1024 × 768 framebuffer, row-major, one raster palette index per byte | Yes |
| `F0200000–F023FFFF` | 262,144 | Tile RAM: 8,192 tiles × 32 bytes | **No** |
| `F0240000–F0247FFF` | 32,768 | BG0 map: up to 128 × 128 entries × 2 bytes | **No** |
| `F0248000–F024FFFF` | 32,768 | BG1 map | **No** |
| `F0250000–F0251FFF` | 8,192 | Sprite table: 128 descriptors × 64 bytes | Yes |
| `F0252000–F02523FF` | 1,024 | Scene palette, working copy: 256 words, RGB in bits 23:0 and the high byte ignored | Yes |

Each region supports the four byte lanes, as the framebuffer does. Any other address in the window returns ERROR. A write refused while rendering returns ERROR and changes nothing. Reads are always allowed.

Superseded by [bus memory v4](memory-v4.md), which adds the Copper banks and graphics scratch.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
