<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Synchronous memory bus v7

Bus memory v7 extends [v6](memory-v6.md) with two ranges inside the existing graphics window, the glyph plane's memories of [peripherals v10](../devices/mmio-v10.md#memory) ([ADR 0030](../../docs/adr/0030-glyph-plane.md)). The CPU remains the sole bus master. The transaction protocol, wait counts, refusal responses and CPU-side handling are those of v6, except that an access meeting a Blitter operand lock now waits with READY low instead of returning ERROR, as [peripherals v10](../devices/mmio-v10.md#blitter-signalling) specifies.

| Range | Contents added | Wait edges before READY | Access edges |
| --- | --- | --- | --- |
| `F02A0000–F02ABFFF` | Glyph map, 49,152 bytes | 1 | 3 |
| `F02B0000–F02B7FFF` | Glyph RAM, 32,768 bytes | 1 | 3 |

Both ranges support all four byte lanes and take no lock, so no access to them is refused. The rest of the former free range stays unassigned and returns ERROR with the window's usual timing: `F02AC000–F02AFFFF` and `F02B8000–F02FFFFF`. Every other range of the [v4 graphics window](memory-v4.md) keeps its contents and rules.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
