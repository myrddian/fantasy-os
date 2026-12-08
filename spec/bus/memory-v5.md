<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Synchronous memory bus v5

Bus memory v5 extends [v4](memory-v4.md) with a RAM size that the board sets, as [ADR 0016](../../docs/adr/0016-memory-layout.md) decides. The transaction protocol, byte lanes, wait counts, ERROR rules and CPU-side timing are those of v4. [Peripherals v6](../devices/mmio-v6.md) adds the `RAM_SIZE` register that reports the size.

| Address range | Device | Permissions | Wait edges before READY |
| --- | --- | --- | --- |
| `00000000` to `RAM_SIZE − 1` | RAM | Read and write | 1 |
| `RAM_SIZE` to `EFFFFFFF` | Unmapped | None | 0, returns ERROR |
| `F0000000–F005FFFF` | [Memory-mapped devices](../devices/mmio-v8.md) | Per device | 0 |
| `F0100000–F02FFFFF` | [Graphics memory window](memory-v4.md), with its Copper banks and scratch | Per region | 1 |
| `FFFE0000–FFFFFFFF` | 128 KiB ROM | Read | 2 |
| All other addresses | Unmapped | None | 0, returns ERROR |

## RAM size

- The RAM size is a whole number of MiB from 16 MiB (`01000000`) to 256 MiB (`10000000`). The reference board has 16 MiB, the default.
- The size is fixed for the life of a machine. Reset, microcode installation and native image loads do not change it. A snapshot records it ([format v9](../snapshots/format-v9.md)).
- The unmapped test address is `RAM_SIZE`, the first byte above RAM. On the reference board it is `01000000`, as in v2 to v4.
- RAM ends below `10000000` on every board, so it never reaches the device window or the graphics memory window, and the graphics layout does not depend on the RAM size.
- Cold initialization fills all of RAM with zero. A native image load clears all of RAM, then writes the image at address zero. v1 to v3 images use the same fixed layouts as before, inside the first 16 MiB.

## Hosts

The monitor, the desktop and MCP take `--ram-mib N` with N from 16 to 256. Any other value, or a second `--ram-mib`, is a usage error. Without the option the machine has 16 MiB.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
