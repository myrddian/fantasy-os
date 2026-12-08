<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v17

ABI v17 extends [ABI v16](c-odin-v16.md) with the glyph plane and Blitter signalling of
[peripherals v10](../devices/mmio-v10.md). `cons32_cpu_abi_version()` reports 17, and Odin checks
for 17 before allocating CPU storage. Every v16 entry point keeps its signature and behaviour.

- **Device size.** `CONS32_DEVICE_BYTES` grows by 81,920 bytes to 40,291,200. The new tail holds
  the glyph map at `CONS32_GLYPH_MAP_OFFSET` (40,209,280, 49,152 bytes, `CONS32_GLYPH_MAP_BYTES`)
  and glyph RAM at `CONS32_GLYPH_RAM_OFFSET` (40,258,432, 32,768 bytes, `CONS32_GLYPH_RAM_BYTES`).
  Every earlier offset is unchanged. The bus bases are `CONS32_GLYPH_MAP_BASE` (`F02A0000`) and
  `CONS32_GLYPH_RAM_BASE` (`F02B0000`). Callers that allocate device storage must use the new
  size, and the Odin bindings' `DEVICE_BYTES`, `GLYPH_MAP_*` and `GLYPH_RAM_*` match it.
- **A new export.**

  ```c
  void cons32_video_glyph_reset(uint8_t *state);
  ```

  It zeroes GLYPH_CONTROL, GLYPH_FONT and GLYPH_ORIGIN, their display copies and the map, and
  loads the boot font into glyphs 0–255 of glyph RAM, with the rest zero. `cons32_devices_reset`
  calls it. The snapshot reader calls it to give a v13 payload the reset glyph plane.
- **Interrupt registers.** PENDING, ENABLE and ACK hold 8 bits, with source 7 BLIT. A device
  array whose PENDING or ENABLE has bit 7 set is now valid for `cons32_devices_valid`; bits 31:8
  are still refused. `cons32_devices_irq` tests all 8 bits.
- **Blitter waits.** `cons32_video_bus` and `cons32_devices_bus` return a not-ready reply, 0, for
  an access locked by the Blitter, where v16 returned a Locked refusal or ERROR.

Snapshots move to [format v14](../snapshots/format-v14.md).

The sizes above are those of ABI v17 as released. During the Blitter v2 work the device array grew
by the 512-byte region table, to 40,291,712 bytes, before the version moved. That size belongs to
[ABI v18](c-odin-v18.md), which defines it, and no ABI v17 build uses it.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
