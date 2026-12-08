<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Disk Plan D2: Geometry from the Boot Block — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement the amendment to [ADR 0023](../../adr/0023-32mib-disk.md), "geometry is data, not constants". After it, the disk's size and region offsets appear only in the hardware model and in `cons32-disk format`.

**Architecture:**
- The device gains a read-only `SECTORS` register.
- The kernel, `cons32-disk` and `fsck` read the geometry from the boot block and check it against the medium.
- Only `format` and `upgrade` compute a geometry, by formula.
- Tests find offsets through one helper.

**Tech Stack:** C17 (hardware model), Odin (`cons32-disk`, machine), C (kernel), HolyC32 (`fsck`), POSIX sh.

**Spec:** ADR 0023 and its amendment. Also read `spec/disk/fat-v3.md`, `spec/devices/mmio-v8.md` and the newest `spec/abi/kernel-v*.md`.

## Global Constraints

- **Process:**
  - Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0023 with its amendment.
  - Owner's rule for disk work: build everything and run the tests that cover the change. That always includes the kernel-versus-`cons32-disk` FAT cross-check, `test-disk`, `tools_fsck` and a shell boot. Do not run the full suite or `test-selfhost`.
  - Each `make test` target stays under 60 s.
- **`SECTORS`:**
  - A read-only full word at `F005420C`, holding 65,536.
  - A write or a partial-lane access returns ERROR.
  - Specified in `spec/devices/mmio-v9.md`, with a successor pointer in v8.
- **Boot block checks,** made by every reader:
  - version 3;
  - total sectors equal to the medium's;
  - table start 1, and table sectors at least ⌈2·total/512⌉;
  - root after the table, data after the root, data start below total;
  - the last usable cluster is the smaller of total − 1 and `FFFD`.

  A failed check names the field.
- **The image format does not change:** `format` must give byte-for-byte today's v3 image. `fat-v3.md` states the formulas, and the table of values stays as their result for 65,536 sectors.
- **No other code holds geometry constants.**
  - **The kernel** takes the sector count from `SECTORS` and the regions from the boot block. `DiskRead`'s bound is `SECTORS`.
  - **`cons32-disk`** takes them from the boot block, or from the image size for `format` and `upgrade`.
  - **`fsck`** takes them from the boot block, and sizes its bitmap from total sectors.
  - **Tests** read offsets through `tests/integration/disk_geometry.sh`, which takes an image and prints table start, root start, data start and total sectors.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **The image is unchanged.** `format` output before and after is byte-identical.
2. **Bad geometry is caught.** A boot block whose total disagrees with the medium, or whose regions overlap, is refused by the kernel mount, `cons32-disk` and `fsck`, each naming the field.
3. **Nothing is left hard-coded.** No `16384`, `65536`, `289`, `257`, `97` or `65` sector constant remains outside the hardware model, `cons32-disk format` and the formula.

---

### Task 1: The `SECTORS` register and geometry-driven readers

**Files:**
- **Hardware:** the hardware disk device, `hardware/devices/`.
- **Kernel:** `kernel/fs.h`, the FAT and disk code, and `DiskRead`.
- **`cons32-disk`:** `toolchain/disk/*.odin`.
- **`fsck`:** `system/tools/fsck.HC`.
- **Tests:** `tests/integration/disk_geometry.sh` (new), and every test with geometry constants.
- **Specs:** `spec/devices/mmio-v9.md`, `spec/disk/fat-v3.md` (the formulas and checks), and the kernel spec.

- [ ] **Step 1: Write failing tests.**
  - Reading `F005420C` gives 65,536. A write gives `Memory_Error`.
  - A crafted image with total sectors set to 65,535 is refused by the kernel mount, by `cons32-disk ls` and by `fsck`, each naming the field.
  - So is an image whose root overlaps the table.
  - `format` output is byte-identical to the image from before the change.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.** Then grep for the constants in Review Focus 3 and remove each one that remains.
- [ ] **Step 4: Run** the covering tests listed in the Global Constraints. Expect PASS.
- [ ] **Step 5: Commit** `disk: geometry from the boot block; the SECTORS register`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
