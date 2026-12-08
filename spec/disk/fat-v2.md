<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# FAT-simple disk format v2

Version 2 of the file system on the 8 MiB block medium of [peripherals v2](../devices/mmio-v2.md). It follows [ADR 0015](../../docs/adr/0015-system-utilities.md). Names grow from 8.3 to 40 bytes, so that the compiler's own sources fit, and every change takes a stamp from a disk-wide counter, so that `make` can compare file ages.

[FAT v1](fat-v1.md) defines everything that this document does not change: the image and sector geometry, the allocation table, the allocation order, the cluster chain rules, the order of effects of `format`, `put`, `write` and `append`, `get` and `rm`, the subdirectory growth rule and the path syntax. Read both. The host tool `cons32-disk` and the kernel implement v2 independently and must produce byte-identical images, stamps and counter included, for the same operations. All multi-byte fields are little-endian.

## What changes

| Item | v1 | v2 |
| --- | --- | --- |
| Boot block version, offset 4 | 1 | 2 |
| Boot block change counter, offset 32 | reserved, 0 | u32 counter, 0 after `format` |
| Directory entry | 32 bytes, 16 per sector | 64 bytes, 8 per sector |
| Name | 8.3, uppercase | up to 40 bytes, stored as written |
| Stamp | none | u32 in each entry |
| Root directory | sectors 65–96, 512 entries | sectors 65–96, 256 entries |

The sector map, the table and the data area are as in v1: boot block in sector 0, table in 1–64, root in 65–96, data clusters 97–16,383.

## Boot block

As in v1, with the version word 2. The u32 at byte offset 32 is the change counter. Bytes 36–511 are reserved for a boot loader, which a writer other than the tool must preserve, and `format` writes them as zero. A reader rejects an image whose magic or fields at offsets 0–28 differ from v1's values. The kernel accepts only version 2 and rejects a v1 image as an invalid boot block. The tool accepts version 1 only as the input of `upgrade`.

## Directory entries

A directory is a sequence of 64-byte entries, 8 to a sector.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 40 | Name, ASCII, padded on the right with `00` |
| 40 | 1 | Attributes. Bit 0 is set for a directory. Other bits are 0 |
| 41 | 3 | Reserved, written as zeros and ignored when read |
| 44 | 4 | Stamp |
| 48 | 4 | First cluster. 0 for an empty file |
| 52 | 4 | Size in bytes. 0 for a directory |
| 56 | 8 | Reserved, written as zeros and ignored when read |

The first name byte selects the state of an entry, as in v1: `00` ends the directory and a writer keeps every byte after the first `00` entry zero, `E5` marks a deleted entry whose slot may be reused, and any other value is a live entry. Deleting an entry sets its first byte to `E5` and leaves the other bytes, stamp included. No valid name begins with `00` or `E5`, because name bytes are in 20–7E.

**Root directory.** The fixed 32 sectors 65–96 hold 256 entries and cannot grow. Adding an entry to a full root fails.

**Subdirectories.** As in v1, with 8 entries per cluster. The first two entries are `.` and `..`, whose names are `.` and `..` padded with `00`, with the directory attribute and **stamp 0**. `..` has first cluster 0 when the parent is the root. A subdirectory that has no free slot gets one new zero-filled cluster appended, from the allocation order, so a directory of n clusters holds 8n entries.

**Adding an entry.** A writer uses the lowest slot in the directory that is `E5` or `00`.

## Names and paths

A name is 1 to 40 bytes. Each byte is in 20–7E (printable ASCII, space included) and is not `/`, so tab, newline and every other control byte are refused: they separate the fields and lines of `DirList` and `ls`. Spaces and a leading dot are allowed. The name is stored as written, in whatever case it was given. Two names are equal when they have the same length and are equal after mapping the bytes `a–z` to `A–Z`, and no other folding applies. A directory therefore never holds two live entries whose names are equal. Creating a name that equals an existing one fails as "already exists", whatever the case of either.

The path separator is `/`. A path is absolute, and `/` alone names the root. Empty components, a trailing `/` and any component that fails the name rule are errors. The components `.` and `..` are resolved before lookup, and `..` at the root stays at the root. A name cannot be `.` or `..` when it is created. A component of 41 or more bytes fails the name rule, so it is an error in every operation, including lookup.

`write` and `append` over an existing entry keep the stored name, with its stored case, and the attribute. Only the stamp, first cluster and size change.

## Change stamps

The counter is the u32 at boot block offset 32. A stamp is a value of that counter. Each of these operations that succeeds takes exactly one stamp:

- `mkdir`, `put` and the creating form of `write` and `append`: the new entry gets the stamp.
- `write` over an existing file, and `append` of one or more bytes to an existing file: the existing entry gets the stamp, together with its new first cluster and size.
- `rename`: the new entry gets the stamp ([rename](#rename)).

`rm`, `get`, `ls`, `append` of 0 bytes to an existing file, and any operation that fails take no stamp. The `.` and `..` entries of a new directory are always written with stamp 0. Only the new directory's entry in its parent is stamped. A directory entry is not stamped when an entry is added to the directory it describes.

**Order of effects.** An operation that takes a stamp does this as its last stage, after every check that could fail has passed and after the order of effects in [v1](fat-v1.md#operations) has allocated and written the data:

1. It adds 1 to the counter.
2. It writes the new counter value to the boot block, offset 32.
3. It stores the new value in the stamp field of the entry that it changes, in the same write as the operation's other updates to that entry (the whole new entry for a create, or the cluster and size for a replace). For a `write` over an existing file the old chain is freed after this.

The next stamp is therefore always the counter plus one, and the stamp in an entry never exceeds the counter. If the counter is `FFFFFFFF` the operation fails before changing anything, with an error that says the counter is exhausted: it does not wrap.

An operation that fails changes nothing: the image, the counter and every stamp stay as they were. The tool achieves this by writing its result only on success. The kernel, and the tool too, decide success before the first write:

- A create (`mkdir`, `put`, or the creating form of `write` and `append`) needs its data clusters (1 for `mkdir`), plus one more cluster when the entry cannot take a free slot and its subdirectory must grow. The operation fails when fewer clusters than that total are free, and it fails on a full root. Both are decided before any cluster, table entry or directory byte is written.
- `write` over an existing file needs the whole new chain free beside the old one (no extra cluster, as no entry is added). `append` needs its new clusters.
- `rename` needs no data clusters, only the one cluster when the destination directory has no free slot and must grow, and it fails on a full root.
- The counter must not be `FFFFFFFF`, which is also checked first.

In particular a failure to add the entry (a full root, no cluster to extend a directory) leaves the counter unchanged.

## Operations

As in v1, with these differences. `mkdir` and `put` add the entry last, so the stamp of the new entry is taken after the chain is allocated and written. `write` over a file rewrites the stamp, cluster and size of the entry in its existing slot. `ls` is unchanged except that names print as stored. Directories print with a trailing `/`, as in v1.

### Rename

`rename FROM TO` moves the live entry that FROM names to the new name TO, in the same directory or in another. The entry keeps its attribute, first cluster and size, so a file's data and a directory's contents stay where they are. These checks come first, in this order, and a failure changes nothing:

1. FROM and TO are valid paths. FROM is not the root, and TO can name a new entry: it is not the root and its last component is not `.` or `..`.
2. FROM exists. When it is a directory, its cluster chain must be valid, or it is corrupt.
3. When FROM is a directory, TO does not lie inside it: TO's components, after `.` and `..` are resolved, do not begin with all of FROM's components followed by at least one more. This is decided on the names alone, before TO's directories are looked up.
4. TO's directory exists, and TO does not. A TO equal to an existing name under the case rule fails as "already exists", unless that name is FROM's own entry: then the rename only changes the case, and it is done in place, below.
5. The paths stay within the kernel's limits ([kernel ABI](../abi/kernel-v1.md#files-and-directories)): FROM and TO each hold at most 16 names at every point of their resolution and at most 255 bytes in their canonical form, a `/` before each name. When FROM is a directory, every entry below it, at TO's path followed by its path relative to FROM, must also hold at most 16 names and 255 bytes, so a rename never makes an entry the kernel cannot reach. An implementation finds this with a walk of FROM's subtree that stops at the first entry beyond a limit, so it never goes deeper than 16 names. A failure is "path too long". The tool enforces these limits only on `rename`, not on the paths of its other commands.
6. The room rule above holds, and the counter is not `FFFFFFFF`.

**A rename in place.** When TO names FROM's own entry, the rename changes only the case of its name. The checks of steps 5 and 6 still apply, but no slot or cluster is needed. The entry is rewritten in its own slot with the name TO as written and a new stamp: the counter, the boot-block word, then the entry. Nothing is allocated, no entry is deleted and no `..` changes.

Otherwise, in order:

1. The new entry is added to TO's directory, as `mkdir` and `put` add one: the lowest free slot, or one new cluster appended when a subdirectory is full. It is a copy of FROM's entry with the name TO as written and a new stamp, taken as above: the counter, the boot-block word, then the entry. The old slot is still live while the new one is chosen, so a rename within one directory never reuses its own slot.
2. FROM's entry is marked deleted, `E5` in its first byte, as `rm` does. Its other bytes, the old stamp included, are kept.
3. When the entry is a directory, the first cluster field of its `..` entry, in the directory's first cluster, is set to TO's directory: 0 for the root, otherwise that directory's first cluster. Its other bytes, stamp 0 included, are kept. The field is written even when the directory has not changed.

Adding before deleting means that a rename interrupted between steps 1 and 2, by a failed transfer (-5) or a lost medium, can leave both entries live, naming the same data. That is the price of never losing the entry. A checker treats two live entries that share a first cluster as corrupt.

## Upgrading a v1 image

`cons32-disk IMAGE upgrade` replaces a v1 image with a v2 image. The result is defined as the image that `format` of v2 followed by these operations produces. It walks the v1 directory tree depth first, to a nesting depth of at most 64 directories below the root, and fails beyond that. It visits the live entries of a directory in slot order, other than `.` and `..`, and it handles a subdirectory immediately after its own entry, before the next entry of the same directory. For each entry it creates a directory with `mkdir`, or a file with `put` of the same bytes. The names are the v1 names, which are uppercase and valid v2 names. Consequently:

- File contents, directory structure and names are kept. Deleted slots, free space and the old cluster numbers are not, and the clusters are allocated afresh in the allocation order.
- The stamps are 1, 2, … in the walk order, and the counter ends equal to the number of entries.
- It fails, changing nothing, when the v1 image is corrupt, when the root holds more than 256 entries, or when the result would not fit. A v2 image is refused with "already".

## Tool

`cons32-disk IMAGE format | ls [-l] PATH | mkdir PATH | put HOSTFILE PATH | write HOSTFILE PATH | append HOSTFILE PATH | get PATH HOSTFILE | rm PATH | rename FROM TO | upgrade`

Everything in the [v1 tool section](fat-v1.md#tool) applies, with these additions.

- `format` writes a v2 image.
- Every command except `format` and `upgrade` refuses a v1 image, with an error that names `cons32-disk IMAGE upgrade`, and changes nothing.
- `ls -l PATH` prints the stamp after the size: `NAME`, a tab, the size or `<DIR>`, a tab, and the stamp in decimal.
- `rename FROM TO` is [rename](#rename). Both are absolute paths.
- `upgrade` needs a v1 image and writes the v2 image over it, only on success.
- Invalid names report the rule: 1 to 40 printable ASCII characters (20–7E) other than `/`.

The kernel implements v2 only.

Superseded by [FAT v3](fat-v3.md), which keeps this format on the 32 MiB medium.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
