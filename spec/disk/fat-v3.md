<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# FAT-simple disk format v3

Version 3 of the file system, on the 32 MiB block medium of [peripherals v8](../devices/mmio-v8.md) and [v9](../devices/mmio-v9.md): 65,536 sectors of 512 bytes, LBA 0 to 65,535. It follows [ADR 0023](../../docs/adr/0023-32mib-disk.md). It is [FAT v2](fat-v2.md) with a larger table, so that one-sector clusters and 16-bit table entries fill the medium.

FAT v2, and [FAT v1](fat-v1.md) for the parts that v2 keeps, define everything that this document does not change: the 64-byte entries, the 40-byte names and their case rule, the change stamps and the counter, the allocation order, the cluster chain rules, the subdirectory growth rule, the path syntax and the order of effects of every operation. The host tool `cons32-disk` and the kernel implement v3 independently and must produce byte-identical images, stamps and counter included, for the same operations. All multi-byte fields are little-endian.

## What changes

| Item | v2 | v3 |
| --- | --- | --- |
| Image | 8 MiB, 16,384 sectors | 32 MiB, 65,536 sectors |
| Boot block version, offset 4 | 2 | 3 |
| Total sectors, offset 8 | 16,384 | 65,536 |
| Table, offsets 12 and 16 | sectors 1–64, start 1, size 64 | sectors 1–256, start 1, size 256 |
| Root directory, offsets 20 and 24 | sectors 65–96, start 65, size 32 | sectors 257–288, start 257, size 32 |
| Data start, offset 28 | 97 | 289 |
| Data clusters | 97–16,383, 16,287 clusters | 289–65,533, 65,245 clusters |
| Reserved table entries | 0–96 | 0–288 and 65,534–65,535 |

## Geometry

The geometry is data: the boot block records it, and the values in this document are what the formulas below give the 65,536 sectors of the medium ([ADR 0023, amendment](../../docs/adr/0023-32mib-disk.md#amendment-geometry-is-data-not-constants)). Only `format` and `upgrade` choose a geometry. For a medium of T sectors they write:

| Region | Formula | For T = 65,536 |
| --- | --- | --- |
| Table | start 1, ⌈2·T/512⌉ sectors | 1, 256 sectors |
| Root | start 1 + table sectors, 32 sectors | 257, 32 sectors |
| Data | start root start + 32 | 289 |
| Last data cluster | the smaller of T − 1 and `FFFD` | 65,533 |

Every other reader, the tool's other commands, the kernel and `fsck`, takes the geometry from the boot block and checks it against the medium before using it. The medium's T is the image size divided by 512 for the tool and the device's SECTORS register for the kernel, and for `fsck` the sector count that `DiskRead` reads the last of and refuses the next. The checks, in this order, each named by its field when it fails:

| Field | Check |
| --- | --- |
| total sectors | equals T |
| table start | is 1 |
| table sectors | at least ⌈2·T/512⌉, one entry per sector, and less than T |
| root start | at or after the table's end, and less than T |
| root sectors | is 32 |
| data start | at or after the root's end, and at most the last data cluster |

The last data cluster is never read from the boot block: it is the smaller of T − 1 and `FFFD`. The kernel also refuses a T above 65,536, which its table cache cannot hold, as a failed total sectors. A table larger than it need be is valid, and its entries past T − 1 are not read. So is a gap between the regions, whose sectors are then neither table, root nor data.

## Layout

The layout of a 32 MiB image from `format`:

| Sectors | Count | Use |
| --- | --- | --- |
| 0 | 1 | Boot block, version 3 |
| 1–256 | 256 | Allocation table: 65,536 entries of 16 bits |
| 257–288 | 32 | Root directory, 256 entries |
| 289–65,533 | 65,245 | Data clusters 289–65,533 |
| 65,534–65,535 | 2 | Not used |

A cluster is one sector, and cluster n is sector n. The entry for cluster n is at byte offset `512 + 2n` of the image, as in v1. The entry values keep their meanings: `0000` is free, `FFFF` ends a chain and `FFFE` is reserved. So the last cluster that an entry can name is `FFFD`, 65,533, and sectors 65,534 and 65,535 are not used. `format` writes `FFFE` into entries 0–288 and 65,534–65,535 and `0000` into the rest.

A chain fails as corrupt when it reaches a free or reserved entry, leaves the data clusters, 289–65,533 here, or is longer than the number of data clusters, 65,245 here. A chain that names 65,534 or 65,535 therefore leaves the data clusters. An operation that would need more clusters than are free fails as "not enough space" before it changes anything, the counter included, as in v2. A file whose last cluster is 65,533 is valid.

## Boot block

As in v2, with version word 3 and the geometry: the magic `C32F`, then the u32 words at offsets 4–28 are the version, total sectors, table start, table sectors, root start, root sectors and data start. For the 32 MiB medium `format` writes 3, 65,536, 1, 256, 257, 32 and 289. The change counter is at offset 32, and bytes 36–511 are reserved as in v2.

A reader checks the magic and the version, then the geometry words as in [geometry](#geometry), and rejects an image that fails. The tool's message names the field after `invalid boot block:`. The kernel's mount fails with -8 and prints `disk: not mounted, error -8: FIELD`, and `fsck` reports `/: bad boot block: FIELD`. The kernel accepts only version 3: a v1 or v2 boot block is an invalid boot block, and the mount fails with -8. The tool accepts versions 1 and 2 only as the input of `upgrade`, and every other command refuses them with an error that names `cons32-disk IMAGE upgrade`.

## Upgrading v1 and v2 images

`cons32-disk IMAGE upgrade` replaces a v1 or v2 image with a v3 image. A v1 or v2 image file is 8 MiB, or 32 MiB as a host exports the medium, in which case only its first 8 MiB are read. The result is 32 MiB.

The result is defined as in [FAT v2's upgrade](fat-v2.md#upgrading-a-v1-image): the image that `format` of v3 followed by a `mkdir` or `put` of every live entry produces, in the walk order defined there. Names, file contents and the directory structure are kept, and clusters are allocated afresh. The stamps depend on the old version:

- **From v1**, which has no stamps, the stamps are 1, 2, … in walk order, and the counter ends equal to the number of entries, as the v1-to-v2 upgrade gives them.
- **From v2**, each new entry then gets the stamp of the entry it copies, and the counter gets the v2 image's counter. So `ls -l` lists the same names, sizes and stamps as before.

It fails, changing nothing, when the old image is corrupt, when a directory is nested more than 64 deep, or when the root holds more than 256 entries. A v3 image is refused with "already".

## Tool

As in [v2](fat-v2.md#tool), with these changes:

- `format` writes a 32 MiB v3 image.
- The commands other than `format` and `upgrade` need a v3 image of exactly 33,554,432 bytes. A file of another size is refused with a message that names both sizes, and a v1 or v2 image with one that names `cons32-disk IMAGE upgrade`.
- `upgrade` needs a v1 or v2 image and writes the v3 image over it, only on success.

The kernel implements v3 only. Its raw `DiskRead` accepts sectors 0 to SECTORS − 1, 0–65,535 on this medium ([kernel v3](../abi/kernel-v3.md#disk)).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
