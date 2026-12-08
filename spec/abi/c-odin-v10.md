<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v10

ABI v10 extends [v9](c-odin-v9.md) with [peripherals v5](../devices/mmio-v5.md) graphics state.
Odin checks `cons32_cpu_abi_version() == 10` before allocating machine state. The canonical
`CONS32_DEVICE_BYTES` grows to **15,043,456**. Offsets through the end of the v4 graphics block
are inherited. [Device payload v5](../snapshots/format-v8.md#device-payload-v5)

The entry points, address ranges and maximum RGB capacity from v9 stay the same:

- `cons32_video_bus` serves the new Copper and scratch windows with the existing graphics wait
  count. Legacy framebuffer access still enters through `cons32_devices_bus`.
- `cons32_video_peek` reads the new readable video offsets without side effects or advancing
  clocks. Invalid or unreadable offsets return 0 without modifying the result.
- `cons32_video_compose` resolves the active raster, Copper display list, front page, scene and
  text. Its result is row-major RGB. The desktop texture and monitor export consume these bytes.
  An inspection or composition call leaves the device payload unchanged.

Reset initializes the new state and continues preserving the mounted disk and sample RAM.

Superseded by [ABI v11](c-odin-v11.md), which passes the RAM size to the bus and the devices.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
