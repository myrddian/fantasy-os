<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v9

Format v9 extends [v8](format-v8.md) with the RAM size of [bus memory v5](../bus/memory-v5.md). It inserts a RAM-size word after the header, and the RAM bytes that follow are that long. Let R be the RAM size in bytes.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 09 00 00 00` |
| 8 | 4 | R, little-endian u32 |
| 12 | 44,416 | CPU block v3, 5,552 little-endian u64 words, with [v5 semantics](format-v5.md#cpu-block-v3) |
| 44,428 | R | RAM bytes |
| 44,428 + R | 131,072 | ROM bytes |
| 175,500 + R | 15,043,456 | Device payload v6 |

The total is 15,218,956 + R bytes, 31,996,172 at 16 MiB.

## Device payload v6

Device payload v6 is [payload v5](format-v8.md#device-payload-v5), the Copper, Blitter and buffered raster state of [peripherals v5](../devices/mmio-v5.md) included, with general register word 24, payload offset 8,706,336, holding R ([peripherals v6](../devices/mmio-v6.md)). Words 25–31 stay reserved and zero.

## Restore

- R must be a valid RAM size: a whole number of MiB from 16 MiB to 256 MiB. Word 24 of the device payload must equal R.
- A snapshot restores only into a machine with R bytes of RAM. Otherwise restore fails and changes nothing, and the monitor reports both sizes in bytes.
- A [v8](format-v8.md) file restores into a 16 MiB machine. It has no RAM-size word, its RAM is 16 MiB and word 24 of its device payload must be 0. Restore sets word 24 to `01000000`.
- Restore rejects every other container version, v7 and older included as in v8, and every v8 rule above still applies.

Superseded by [format v10](format-v10.md), which assigns the CPU block v4 fields.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
