<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v6

Peripherals v6 extends [v5](mmio-v5.md) with the `RAM_SIZE` register of [bus memory v5](../bus/memory-v5.md) in the page at `F005D000`, which v5 leaves free: the v5 video registers, Copper and Blitter included, stay in `F005C000–F005C0FF`. Every other device keeps its v5 register and timing contract.

Devices are versioned by the peripherals spec, not the ISA, so native v1 to v3 images see peripherals v6 too: their read of `F005D000` returns `RAM_SIZE`, where peripherals v5 returned ERROR.

## RAM size

| Address | Register | Access | Meaning | Reset |
| --- | --- | --- | --- | --- |
| `F005D000` | RAM_SIZE | R | The RAM size in bytes, a whole number of MiB from `01000000` to `10000000` | The board's RAM size |

- RAM_SIZE takes aligned full-word reads only. A write, a read with fewer than four byte lanes and any access to `F005D004–F005DFFF` return ERROR and change nothing.
- The value never changes while the machine runs. Reset sets it from the board, and a snapshot restores it.
- Native `LOADB` and `LOADH` read the whole aligned word ([native ISA v2](../isa/native-v2.md#memory-access)), so they read a byte or halfword of RAM_SIZE. `STOREB` and `STOREH` write partial lanes and return ERROR.
- The device payload keeps the size in general register word 24 ([snapshot v9](../snapshots/format-v9.md#device-payload-v6)).

Superseded by [peripherals v7](mmio-v7.md), which adds the native v5.1 refusal codes.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
