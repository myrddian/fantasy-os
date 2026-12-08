<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# FAT-simple disk format v1

**Superseded by [FAT v2](fat-v2.md)**, which widens names to 40 bytes and adds change stamps. This document remains the reference for the layout, the allocation table, the allocation order and the order of effects that v2 inherits.

This is the file system on the 8 MiB block medium of [peripherals v2](../devices/mmio-v2.md): 16,384 sectors of 512 bytes, LBA 0 to 16,383. It follows [ADR 0011](../../docs/adr/0011-phase5c-kernel.md). The host tool `cons32-disk` and the kernel implement it independently and must produce byte-identical images for the same operations.

An image file is the raw sectors, with no header, exactly 8,388,608 bytes. This is the format the monitor loads with `--disk` and writes with `--disk-out`. All multi-byte fields are little-endian.

## Layout

A cluster is one sector, and cluster number n is sector n. The sectors are laid out as follows.

| Sectors | Count | Contents |
| --- | --- | --- |
| 0 | 1 | Boot block |
| 1–64 | 64 | Allocation table |
| 65–96 | 32 | Root directory |
| 97–16,383 | 16,287 | Data area (clusters 97–16,383) |

## Boot block

Sector 0. Fields are 32-bit words at the byte offsets below. A reader rejects an image whose magic, version or any field differs from the value shown. A boot loader may use the reserved bytes, so a writer other than the tool must preserve them.

| Offset | Value | Field |
| --- | --- | --- |
| 0 | `43 33 32 46` | Magic, "C32F" |
| 4 | 1 | Format version |
| 8 | 16,384 | Total sectors |
| 12 | 1 | Table start sector |
| 16 | 64 | Table sectors |
| 20 | 65 | Root directory start sector |
| 24 | 32 | Root directory sectors |
| 28 | 97 | Data area start sector (first data cluster) |
| 32–511 | 0 | Reserved for a boot loader. `format` writes zeros |

## Allocation table

The table has one 16-bit entry for each cluster, 16,384 entries in 64 sectors. The entry for cluster n is at byte offset `512 × 1 + 2n` of the image, so table sector k holds entries 256k to 256k + 255.

| Entry | Meaning |
| --- | --- |
| `0000` | Free |
| `FFFF` | Last cluster of a chain |
| `FFFE` | Reserved. Entries 0–96 hold this value, covering the boot block, table and root directory |
| other | The next cluster of the chain, in 97–16,383 |

A file or subdirectory is a chain of clusters from its first cluster. A reader fails with a corrupt-image error when a chain reaches a free or reserved entry, leaves 97–16,383, or is longer than 16,287 clusters. A file of size s uses `ceil(s / 512)` clusters. The last cluster is zero padded. Freeing never writes to the data area: freed clusters and the entries of a deleted directory keep their bytes. A reader rejects a file as corrupt when its chain is shorter or longer than `ceil(s / 512)` clusters, or when s is 0 and the first cluster is not 0.

**Allocation order.** To allocate a cluster, scan upward from cluster 97 and take the lowest cluster whose entry is `0000`. A chain of k clusters takes k such clusters in ascending order, each linked to the next, and the last is marked `FFFF`. Freeing a chain sets every entry in it to `0000`. The tool and kernel follow this rule so that equal operations produce equal images.

## Directory entries

A directory is a sequence of 32-byte entries. A sector holds 16 entries.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 8 | Name, uppercase, padded on the right with spaces |
| 8 | 3 | Extension, uppercase, padded on the right with spaces |
| 11 | 1 | Attributes. Bit 0 is set for a directory. Other bits are 0 |
| 12 | 14 | Reserved, written as zeros and ignored when read |
| 26 | 2 | First cluster. 0 for an empty file |
| 28 | 4 | Size in bytes. 0 for a directory |

The first name byte selects the state of an entry. `00` ends the directory: no later entry is in use, and a writer keeps every byte after the first `00` entry zero. `E5` marks a deleted entry whose slot may be reused. Any other value is a live entry. Deleting an entry sets its first byte to `E5` and leaves the other bytes.

**Root directory.** It is the fixed 32 sectors 65–96, 512 entries, and cannot grow. It has no `.` or `..` entries. Adding an entry to a full root fails.

**Subdirectories.** A subdirectory is a file whose chain holds entries and whose size field is 0. Its first two entries are `.` (the directory itself) and `..` (its parent), named `.` and `..` padded with spaces, with the directory attribute. `..` has first cluster 0 when the parent is the root. A reader rejects a directory entry whose first cluster is below 97 as corrupt, so no subdirectory aliases the root. A directory is empty when it has no live entries other than `.` and `..`. When a subdirectory has no free slot, a new cluster from the allocation order above, zero filled, is appended to its chain.

**Adding an entry.** A writer uses the lowest slot in the directory that is `E5` or `00`.

## Names and paths

A name is 1 to 8 characters, optionally followed by a dot and 1 to 3 characters. The allowed characters are `A–Z`, `0–9` and `! # $ % & ' ( ) - @ ^ _ { } ~`. Names are ASCII: any byte at or above `80` is invalid. Input is accepted in either ASCII case and stored in uppercase, folding only `a–z`. Names compare case-insensitively. The path separator is `/`. A path is absolute and must start with `/`, and `/` alone names the root. Empty components, a trailing `/` and any component that fails the name rule are errors. The components `.` and `..` are resolved before lookup, and `..` at the root stays at the root. A name cannot be `.` or `..` when it is created.

## Operations

These effects are the same for the tool and the kernel.

- **format** writes the whole image: sector 0 as above, entries 0–96 of the table `FFFE`, and every other byte zero.
- **mkdir PATH** fails if the name exists or the parent is missing or not a directory. It allocates one cluster, zero fills it and writes `.` and `..`, and then adds the entry (which may extend the parent).
- **put** creates a file whose name does not yet exist. It allocates the whole chain first, writes the data, and then adds the entry. It fails, changing nothing, when the data does not fit in the free clusters or the parent directory cannot take another entry.
- **write PATH** creates a file, or replaces it when the name exists. A directory is refused. The order of effects is part of the format, because it decides which clusters the file ends up in:
  1. A new file allocates its whole chain, lowest free clusters first, writes the data and then adds the entry, as `put` does.
  2. An existing file allocates the new chain, lowest free clusters first, **while the old chain is still allocated**, so the new chain never reuses the old one's clusters. It writes the data, then rewrites the cluster and size of the entry in its existing slot (the name and attribute do not change), and only then frees the old chain. A chain of zero bytes has no clusters and first cluster 0.
  3. It fails, changing nothing, when the free clusters cannot hold the whole new chain. A write over a file therefore needs room for the new chain in addition to the old one.
- **append PATH** extends a file. Appending to a missing name is `write`: an append to a missing name creates the file, even with 0 bytes. A directory is refused. Appending 0 bytes changes nothing. Otherwise, with S the old size, D the appended bytes and H = ceil(S / 512) the old cluster count:
  1. It allocates ceil((S + D) / 512) - H new clusters, lowest free first, and links the old last cluster to the first new one. For an empty file the first new cluster becomes the entry's first cluster, written with the size.
  2. It writes the data, filling the free tail of the old last cluster first and then the new clusters in order. New clusters are zero filled beyond the data.
  3. It updates the entry size last. It fails, changing nothing, when too few clusters are free.
- `write` and `append` reject a corrupt target chain as corrupt, before any change, even when the append is 0 bytes. A chain is corrupt by the rules of the [allocation table](#allocation-table).
- **get** reads the chain of a file up to its size.
- **rm** deletes a file, freeing its chain, or an empty directory. It refuses the root and a directory that is not empty.

Tools fail without changing the image. The kernel reports the same conditions as errors.

## Tool

`cons32-disk IMAGE format | ls PATH | mkdir PATH | put HOSTFILE PATH | write HOSTFILE PATH | append HOSTFILE PATH | get PATH HOSTFILE | rm PATH`

`format` creates or replaces IMAGE with an empty 8 MiB image. The other commands need an existing image of exactly 8 MiB with a valid boot block. `ls` prints one line for each live entry other than `.` and `..`, in directory order: `NAME.EXT`, a tab and the size for a file, and `NAME.EXT/`, a tab and `<DIR>` for a directory. Every command that changes the image writes a complete copy and renames it over IMAGE only on success. Errors print `cons32-disk: MESSAGE` to standard error and exit with status 1, and a malformed command line exits with status 2.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
