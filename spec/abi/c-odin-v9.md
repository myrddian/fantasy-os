<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v9

ABI v9 extends [v8](c-odin-v8.md) with the [peripherals v4](../devices/mmio-v4.md) graphics device. Odin checks `cons32_cpu_abi_version() == 9` before allocation. The canonical device array has `CONS32_DEVICE_BYTES = 12560128` bytes and follows the [snapshot v7 device layout](../snapshots/format-v7.md#device-payload-v4). Reset initializes the graphics block and still preserves the block medium and sample RAM.

```c
#define CONS32_GFX_BASE UINT32_C(0xf0100000)
#define CONS32_GFX_END UINT32_C(0xf0300000)
#define CONS32_VIDEO_BASE UINT32_C(0xf005c000)
#define CONS32_COMPOSE_MAX_BYTES (UINT32_C(3) * 1024 * 768)

uint64_t cons32_video_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                          uint32_t lanes, uint32_t waited);
uint32_t cons32_video_compose(const uint8_t *state, uint8_t *rgb, uint32_t capacity,
                              uint32_t *width, uint32_t *height);
uint32_t cons32_video_peek(const uint8_t *state, uint32_t offset, uint32_t *value);
```

- `cons32_video_bus` serves the graphics window with the `cons32_memory_cycle` wait protocol: it returns 0 until `waited ≥ 1` for graphics READ and WRITE requests. The address is an absolute byte address in the graphics window. The video registers stay behind `cons32_devices_bus`.
- `cons32_video_compose` writes 3 × width × height RGB bytes, row-major, writes the dimensions through the output pointers and returns 1. It returns 0 and writes nothing when capacity is too small.
- `cons32_video_peek` returns a register's value as a read would, without side effects, or 0 without modifying the result for an invalid or unreadable offset. The offset is relative to `CONS32_VIDEO_BASE`.

Superseded by [ABI v10](c-odin-v10.md), which adds the Copper and Blitter state.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
