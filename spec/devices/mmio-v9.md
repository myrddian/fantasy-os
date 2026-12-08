<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v9

Peripherals v9 extends [v8](mmio-v8.md) with a register that reports the block medium's size ([ADR 0023, amendment](../../docs/adr/0023-32mib-disk.md#amendment-geometry-is-data-not-constants)). Every other device, and every other part of the block medium, keeps its v8 contract.

## Block medium

| Address | Name | Access | Value |
| --- | --- | --- | --- |
| `F0054200` | LBA | read, write | as in v8 |
| `F0054204` | Status | read | as in v8 |
| `F0054208` | Command | write | as in v8 |
| `F005420C` | SECTORS | read | the medium's sector count, 65,536 |

SECTORS is a read-only full word. It holds the number of sectors on the medium, so valid LBA is 0 to SECTORS − 1. A read returns it with READY on the access's edge, whatever the status, a busy transfer included. A write returns ERROR and changes nothing, and so does any access with fewer than four byte lanes. In the [refusal table of v7](mmio-v7.md), a SECTORS write is a Direction refusal and a partial-lane access a Width refusal, as for the other disk registers, and the legacy profile observes ERROR for both. Reset leaves it unchanged, and it is not part of a snapshot: it is a property of the medium.

The medium is still 65,536 sectors of 512 bytes, 32 MiB, and an LBA of SECTORS or more still gives status 3. Software takes the size from SECTORS rather than assuming it: the kernel bounds `DiskRead` by it and checks a disk's boot block against it before it mounts ([FAT v3](../disk/fat-v3.md#boot-block)).

## Image files

As in [v8](mmio-v8.md#image-files).

Superseded by [peripherals v10](mmio-v10.md), which adds the glyph plane over the 1024 × 768 raster.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
