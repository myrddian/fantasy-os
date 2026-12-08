<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v11

Format v11 is [v10](format-v10.md) with the 32 MiB block medium of [peripherals v8](../devices/mmio-v8.md). The CPU block keeps the [v4 fields](format-v10.md#cpu-block-v4) of v10. The device payload grows by 25,165,824 bytes, and the parts before it are unchanged. Let R be the RAM size in bytes.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 0B 00 00 00` |
| 8 | 4 | R, little-endian u32 |
| 12 | 44,416 | CPU block v4, 5,552 little-endian u64 words, as in [v10](format-v10.md#cpu-block-v4) |
| 44,428 | R | RAM bytes |
| 44,428 + R | 131,072 | ROM bytes |
| 175,500 + R | 40,209,280 | Device payload v7 |

The total is 40,384,780 + R bytes, 57,161,996 at 16 MiB.

## Device payload v7

Device payload v7 is [payload v6](format-v9.md#device-payload-v6) with the block medium at payload offset 308,736 grown from 8,388,608 to 33,554,432 bytes, sectors 0–65,535 in order. Every later part of the payload keeps its order and size and moves 25,165,824 bytes later. General register word 24, which holds R, is at payload offset 33,872,160.

## Restore

- R must be a valid RAM size: a whole number of MiB from 16 MiB to 256 MiB. Word 24 of the device payload must equal R.
- A snapshot restores only into a machine with R bytes of RAM. Otherwise restore fails and changes nothing, and the monitor reports both sizes in bytes.
- The CPU block follows the v10 rules for a v5.1 or legacy profile.
- Restore rejects every other container version, v10, v9 and v8 included, because their device payloads hold the 8 MiB medium.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
