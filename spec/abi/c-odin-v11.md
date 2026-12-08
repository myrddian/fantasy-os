<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v11

ABI v11 extends [v10](c-odin-v10.md) with the RAM size of [bus memory v5](../bus/memory-v5.md) and the `RAM_SIZE` register of [peripherals v6](../devices/mmio-v6.md). Odin checks `cons32_cpu_abi_version() == 11` before allocation. The device array keeps the v10 size, `CONS32_DEVICE_BYTES = 15043456` bytes, and follows the [snapshot v9 device layout](../snapshots/format-v9.md#device-payload-v6). The video entry points of v10 are unchanged.

```c
#define CONS32_RAM_BYTES UINT32_C(0x01000000)
#define CONS32_RAM_MAX_BYTES UINT32_C(0x10000000)
#define CONS32_RAM_UNIT_BYTES UINT32_C(0x00100000)

uint64_t cons32_memory_cycle(uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes, uint32_t command,
                             uint32_t address, uint32_t data, uint32_t lanes, uint32_t waited);
void cons32_devices_reset(uint8_t *state, uint32_t ram_bytes);
```

- `CONS32_RAM_BYTES` is the default and the minimum RAM size, not the only one. A valid size is a multiple of `CONS32_RAM_UNIT_BYTES` from `CONS32_RAM_BYTES` to `CONS32_RAM_MAX_BYTES`.
- `cons32_memory_cycle` takes the RAM size in bytes after `rom`. The caller owns `ram`, which holds `ram_bytes` bytes of a valid size. An address at or above `ram_bytes` that is not a ROM read returns READY | ERROR.
- `cons32_devices_reset` stores `ram_bytes`, a valid size, in the RAM_SIZE state word. It still preserves the block medium and sample RAM.
- `cons32_devices_valid` also requires a valid size in the RAM_SIZE word.
- The Odin `machine.init` takes `ram_bytes`, 16 MiB by default, and rejects an invalid size. The machine passes its size to every memory cycle and device reset.

## Native images

`load_native` selects a fourth microcode image for C32N version 4, built from the same shared sources:

| Image | Selected by | Initialization |
| --- | --- | --- |
| v4 | C32N version 4 | The layout of the RAM size and the trap delivery of [native ISA v4](../isa/native-v4.md) |

The v1 to v3 images and their selection are those of [v7](c-odin-v7.md#native-images).

- `load_native` rejects a v4 image that ends above `ram_bytes − 200000h` and leaves the machine unchanged. `native_load_error` gives a host the reason, which names both sizes for such an image.
- `NATIVE_IMAGE_CAPACITY` is the largest image any machine can load, a v4 image for 256 MiB. A host reads one byte more, so that it reads every loadable file whole.

Superseded by [ABI v12](c-odin-v12.md), which adds the native v5.1 bus profile.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
