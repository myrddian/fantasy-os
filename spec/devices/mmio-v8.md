<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v8

Peripherals v8 extends [v7](mmio-v7.md) with a 32 MiB block medium ([ADR 0023](../../docs/adr/0023-32mib-disk.md)). Every other device keeps its v7 register, refusal and timing contract.

## Block medium

The medium has 65,536 sectors of 512 bytes, a capacity of 32 MiB. Valid LBA is 0–65,535, and an LBA of 65,536 or more gives status 3, as in [peripherals v2](mmio-v2.md#block-medium). Nothing else changes:

- the registers at `F0054200–F0054208`;
- the buffer window at `F0054000–F00541FF`;
- the commands;
- the 32-edge transfer;
- the status values;
- IRQ source 3, raised on the edge that status becomes 2 or 3.

Reset preserves the medium, as in v7. The device payload holds the whole medium ([snapshot v11](../snapshots/format-v11.md#device-payload-v7)).

## Image files

A host loads the medium from an image file of exactly 33,554,432 bytes and refuses a file of any other size, the 8,388,608 bytes of the v7 medium included, with a message that names both sizes. `--disk-out` writes all 33,554,432 bytes. The file system on the medium is [FAT v3](../disk/fat-v3.md).

Superseded by [peripherals v9](mmio-v9.md), which adds the read-only SECTORS register at `F005420C`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
