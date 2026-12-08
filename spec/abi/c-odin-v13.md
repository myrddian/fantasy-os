<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v13

ABI v13 extends [v12](c-odin-v12.md) with the 32 MiB block medium of [peripherals v8](../devices/mmio-v8.md). Odin checks `cons32_cpu_abi_version() == 13` before allocation. The entry points of v12, the bus profile ones included, are unchanged.

```c
#define CONS32_SECTOR_COUNT UINT32_C(65536)
```

- `CONS32_DISK_BYTES` grows to 33,554,432 bytes, and `CONS32_DEVICE_BYTES` to 40,209,280 bytes. The device array follows the [snapshot v11 device layout](../snapshots/format-v11.md#device-payload-v7): every offset after the medium, from `CONS32_TEXT_OFFSET` on, is 25,165,824 bytes later than in v12.
- The Odin bindings' `DISK_BYTES` and the offsets derived from it change to match.
- The Odin machine allocates the medium once, inside its device array. `load_disk` takes an image of exactly `DISK_BYTES` and refuses any other size, naming both sizes. `copy_disk` and `--disk-out` give all `DISK_BYTES`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
