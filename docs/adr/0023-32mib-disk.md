<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0023 · A 32 MiB disk

**Status:** Accepted. The owner chose a fixed 32 MiB disk on 2026-11-28, over a disk sized per image and over a format change for more than 32 MiB. Items marked *ruling* were decided by the writer.

## Context

The block medium of [peripherals v2](../../spec/devices/mmio-v2.md) is fixed at 8 MiB: 16,384 sectors of 512 bytes. [FAT v2](../../spec/disk/fat-v2.md) fills it with one-sector clusters and a table of 16-bit entries in sectors 1–64.

After the utilities and the C library, the system disk is about 74% full: 12,124 of 16,287 data clusters. The self-host image adds the compiler's 73 sources on top of the system disk. Every new program, help page and test makes it worse.

The owner noted that compatibility with old formats is not required yet.

## Decision

- **The medium is 32 MiB:** 65,536 sectors of 512 bytes, LBA 0–65,535. It is specified as [peripherals v8](../../spec/devices/mmio-v8.md), the successor of [peripherals v7](../../spec/devices/mmio-v7.md). An LBA of 65,536 or more gives status 3, as an out-of-range LBA does today. Every other part of the device is unchanged:
  - the registers;
  - the buffer window;
  - the commands;
  - the 32-edge transfer;
  - the status values;
  - IRQ source 3.
- **Image files are exactly 32 MiB** (*ruling*). A host given a file of any other size refuses it, with a message naming both sizes. Snapshots carry the whole medium, so the snapshot format gets a new version.
- **FAT v3, the 32 MiB geometry of FAT v2:**

  | Sectors | Use |
  | --- | --- |
  | 0 | Boot block, version 3 |
  | 1–256 | Table: 65,536 16-bit entries, one per sector |
  | 257–288 | Root directory, 256 entries |
  | 289–65,533 | Data clusters |

  - Entries `0000` (free), `FFFF` (end of a chain) and `FFFE` (reserved) keep their meanings, so the last cluster that can be named is `FFFD`, 65,533. Sectors 65,534 and 65,535 are not used (*ruling*), and their table entries are `FFFE`.
  - Entries 0–288 are `FFFE`.
  - The boot block's geometry words (total sectors, table start and size, root start and size, data start) hold these values. Readers check them.
  - Everything else is FAT v2: the 64-byte entries, the 40-byte names, the change stamps and every order of effects.
  - This gives 65,245 data clusters, about 31.9 MiB.
- **Old images.** A FAT v2 image is rejected with a message that names `cons32-disk IMAGE upgrade`. `upgrade` converts a v2 image to v3, keeping its names, data and stamps (*ruling*: it is cheap, because the tool already upgrades v1 to v2). Compatibility is not otherwise kept.
- **The kernel and `cons32-disk` both implement v3** and keep their byte-for-byte cross-check. `/BIN/FSCK` checks v3.
- **The C–Odin ABI and the snapshot format get new versions,** the next numbers after the current ones.

## Consequences

- The system and self-host disks have room again: about four times as many data clusters.
- Images, snapshots and the transfer buffer of a host grow from 8 to 32 MiB. The emulator allocates the medium once.
- Every v2 image must be rebuilt or upgraded.
- Going past 32 MiB later needs multi-sector clusters or 32-bit table entries: a FAT format change and a new ADR.

## Alternatives

| Alternative | Why not |
| --- | --- |
| Disk size per image, 8–32 MiB | More cases in every reader and in the device for no current need. The owner chose one size |
| Larger than 32 MiB now | Needs a new cluster scheme. 32 MiB is the limit of one-sector clusters with 16-bit entries |
| Keep 8 MiB and slim the disk | Only postpones the problem |

## Amendment: geometry is data, not constants (2026-11-28)

Moving from 8 to 32 MiB meant editing the same sizes and offsets in the device, `cons32-disk`, the kernel, `fsck` and about a dozen test scripts, although the boot block already records the geometry. The owner asked for that to stop being an issue:

- **The device reports its size.** A read-only word `SECTORS` at `F005420C` holds the medium's sector count, 65,536. Writes and partial-lane accesses return ERROR. Peripherals v9 records it.
- **The boot block is authoritative.** The kernel, `cons32-disk` and `fsck` take every region from the boot block's geometry words, and check them against the medium before use:
  - total sectors must equal the medium's;
  - the table must hold one entry per sector;
  - the regions must be in order and must not overlap.

  A failed check is a mount error naming the field.
- **Only `format` chooses a geometry.** It derives one from the medium's size by formula, and so does `upgrade`:

  | Region | Formula |
  | --- | --- |
  | Table | sectors 1 to ⌈2·total/512⌉ |
  | Root | 32 sectors after the table |
  | Data | the rest |
  | Last cluster | the smaller of total − 1 and `FFFD` |

  For 65,536 sectors this gives the FAT v3 values above.
- **Tests derive offsets** from the boot block through one shared helper. No test hard-codes a sector number.
- **The 32 MiB size stays fixed.** The size lives in two places only: the hardware model's sector count and `cons32-disk format`'s default.

The owner also noted that FAT may be outgrown: an ext2-like file system is a possible later ADR. Keeping the kernel's file calls as the only interface to the format leaves room for that.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
