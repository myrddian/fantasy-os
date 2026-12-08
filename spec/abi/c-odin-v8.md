<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v8

ABI v8 extends [v7](c-odin-v7.md) with the sound device defined by [peripherals v3](../devices/mmio-v3.md). The CPU contract, including the native-mode `Memory_Error` vector and fault-address latch, is inherited from v7. Odin checks `cons32_cpu_abi_version() == 8` before allocation.

The device byte array has `CONS32_DEVICE_BYTES = 10821120` bytes. The register block, sample engine, signed stereo output queue and 2 MiB private sample RAM use the canonical [snapshot v6 device layout](../snapshots/format-v6.md#device-payload-v3). The caller supplies a zeroed array for cold initialization and calls `cons32_devices_reset` to establish reset values. Subsequent resets preserve the block medium and sample RAM.

```c
uint32_t cons32_audio_read(uint8_t *state, int16_t *frames, uint32_t capacity);
uint32_t cons32_sound_peek(const uint8_t *state, uint32_t offset, uint32_t *value);
```

`cons32_audio_read` drains up to capacity frames in time order. The caller provides room for `2 × capacity` signed 16-bit values, interleaved left then right. The return value counts frames. The device retains at most `CONS32_SAMPLE_CAPACITY = 4096` frames and produces `CONS32_SAMPLE_RATE = 44100` frames per nominal second.

`cons32_sound_peek` returns 1 and writes the value that an aligned full-word read at `F005B000 + offset` would return. An invalid offset returns 0 without writing the result. Inspection does not tick the machine, drain audio or advance SRAM_ADDR on a SRAM_DATA read. The guest writes sample RAM through its bus port.

Callers serialize operations on each machine. The IRQ level still reflects PENDING & ENABLE from the previous device tick and now includes sound source 5.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
