<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Synchronous memory bus v4

Bus memory v4 extends [v3](memory-v3.md) inside its existing graphics window. The CPU remains the
sole bus master. The video device performs Blitter transfers through its own graphics memory
ports, with admission and duration specified by [peripherals v5](../devices/mmio-v5.md#blitter).

| Range | Contents added | Wait edges before READY | Access edges |
| --- | --- | --- | --- |
| `F0254000–F0255FFF` | Scene Copper bank 0 | 1 | 3 |
| `F0256000–F0257FFF` | Scene Copper bank 1 | 1 | 3 |
| `F0258000–F0259FFF` | Display Copper bank 0 | 1 | 3 |
| `F025A000–F025BFFF` | Display Copper bank 1 | 1 | 3 |
| `F0260000–F029FFFF` | 256 KiB graphics scratch | 1 | 3 |

The new windows support all four byte lanes. Remaining unassigned ranges return ERROR, including
`F0252400–F0253FFF`, `F025C000–F025FFFF` and `F02A0000–F02FFFFF`.

The two existing framebuffer windows retain their addresses and wait counts. A window selects a
physical framebuffer according to its raster's buffered state. The original store and two private
pages have the same row stride and byte-lane behavior. The CPU window resolves to either the
original store or the private draw page. Scanout uses the original store or the private front page.
[Buffered raster rules](../devices/mmio-v5.md#buffered-rasters)

Reads and writes rejected by Copper, framebuffer, render or Blitter locks return ERROR without
modifying state. Legacy framebuffer refusals occur at the existing zero-wait response. The
graphics window evaluates its locks on the normal ready edge, after the existing wait.

Superseded by [bus memory v5](memory-v5.md), which makes the RAM size a board setting.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
