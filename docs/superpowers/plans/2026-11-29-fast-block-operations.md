<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Fast Block Operations — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement [ADR 0029](../../adr/0029-fast-block-operations.md):
- make MOVEW, MOVEB, FILLW, FILLB and OUTW about three times faster;
- add the MOVER, FILLR and MOVEK rectangle operations;
- tune both against a measurement bench.

**Architecture:**
- **The bench comes first.** Task 1 builds `make bench-blocks` and records today's numbers.
- **Tuning is measured as it goes.** Tasks 2 and 3 change the microcode, measure with the bench after each change, and refresh the spec's edge tables from it.
- **Task 4** exposes the operations to C through compiler builtins and a small arch header, and retunes libc.
- **Task 5** records the results in the ADR.

**Tech Stack:**
- microcode (`.uasm`, assembled by `cons32-microasm`);
- C17 hardware model;
- Odin tests and bench tools;
- the C compiler subset;
- POSIX sh integration tests.

**Spec:** [ADR 0029](../../adr/0029-fast-block-operations.md). Also read [native ISA v5.1](../../../spec/isa/native-v5.1.md) (block semantics), [native ISA v6](../../../spec/isa/native-v6.md), [processor v1](../../../spec/microarchitecture/processor-v1.md) (bus timing, stalls, fault points) and [native fetch v6](../../../spec/microarchitecture/native-fetch-v6.md).

## Global Constraints

- **Process:**
  - Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0029 before each task.
  - Run `LC_ALL=C make test` before each commit, and `make test-all` once at the end.
  - Never run `make test-selfhost`.
  - Each `make test` target stays under 60 s.
- **Measurements are not validation (owner).**
  - Timing is measured with `make bench-blocks` while tuning. No timing check goes into `make test`, `make test-all` or any test target.
  - Validation tests check behaviour only: results, faults, interrupts and snapshots.
  - Run `make bench-blocks` and `make test-emulator-performance` on their own, never in parallel with other work.
- **FPGA-implementable (owner).** Everything is microcode on the existing CPU v1 datapath: no new datapath units, registers, bus masters or host-only shortcuts. The C model's edge behaviour is what an FPGA build would do.
- **Versioning:** amend native ISA v6 in place, with no new image version. Old v6 images with the old edge timing are not kept.
- **Opcodes:**
  - The five block operations keep `3E–42`, their stack effects, results and 32-unit chunks.
  - MOVER is `46`, FILLR `47` and MOVEK `48`. The custom no-operand range becomes `44` and `49–FD`.
- **Fault report:**
  - A hard fault inside a chunk leaves the chunk-start operands on the stack, or the chunk-start descriptor, and the fault address latch names the access.
  - A flagged refusal returns the exact count outstanding.
- **Targets** (ADR 0029 §4), checked by reading the bench. If one is out of reach, record the measured number and the reason in ADR 0029, and do not cram code to reach it.

  | Measure | Target |
  | --- | ---: |
  | MOVEW, each further word, RAM to RAM | ≤ 9 |
  | MOVEW, each further word, RAM to draw page | ≤ 10 |
  | FILLW, each further word | ≤ 5 |
  | MOVEW, 1 unit | ≤ 70 |
  | MOVER, 320 × 240 bytes, RAM to draw page | ≤ 200,000 |
  | MOVEK, each further byte | ≤ 10 |
  | Longest span without an interrupt point | ≤ 937 |
  | `test-emulator-performance` guest MHz | no lower than before |
- **Program code stays high-level.** Programs reach the new operations only through `system/include/cons32_block.h`. Only that header and libc's `profile/memory.c` use the block builtins.
- **Size limits:** split `.uasm` files along operations, following the coding standard's file limits.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **An interrupt or task switch in the middle of a rectangle,** including exactly at a row's end. The rectangle resumes and finishes with the same bytes as an uninterrupted run. Task 3 tests this.
2. **A rectangle into a sealed draw page,** right after `gfx_present`. It faults or refuses exactly as a plain store would, and never writes part of a row silently. Task 3 tests this.
3. **Overlapping MOVEW in both directions** after the rewrite, with lengths of 1, 31, 32, 33 and 1,000 words and every byte offset for MOVEB. The result equals `memmove`. Task 2 tests this.
4. **Degenerate rectangles:**
   - a zero width or zero rows does nothing and returns 0;
   - a stride smaller than the width traps with reason 15;
   - a rectangle touching the data-stack homes traps with reason 15.

   Task 3 tests these.
5. **A snapshot taken inside a chunk** of each of the eight operations restores and finishes identically. Tasks 2 and 3 test this.

---

### Task 1: The bench, with today's numbers

**Files:**
- **New:** `tools/blockbench/main.odin`.
- **Changed:**
  - `tests/integration/native-blocks.sh`, removing `measure_block` and its exact edge checks; the encoding, disassembly and chunk-continuation checks stay;
  - `Makefile`, adding `bench-blocks` to `.PHONY` and to no test target;
  - `docs/adr/0029-fast-block-operations.md`, for the baseline column.

**Interfaces:**
- **Produces `make bench-blocks`.**
  - It prints one line per operation and target. Each line gives the operation, the target, the edges for 1, 2, 32 and 33 units, the marginal edges per unit over 4,096 units, the host ms per MiB, and the ADR target.
  - The targets are RAM to RAM, and RAM to the 1024 × 768 draw page at `F0100000` with buffered raster 1 enabled.
  - It always exits 0.

- [ ] **Step 1: Implement the bench.**
  - Assemble the same small fixtures `measure_block` used: LITs, the block and HALT, plus the draw-page setup.
  - Run them headless through the batched C interface, as `tools/emulatorbench` does.
  - Time the host with Odin's `time`.
- [ ] **Step 2: Check it against the old checks.** Its 1-, 2-, 32- and 33-unit edges must equal the old `measure_block` table, for example MOVEW forward 118, 144, 924 and 937+118.
- [ ] **Step 3: Remove the exact edge checks** from `native-blocks.sh`, and run `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 4: Record the baseline.** Run `make bench-blocks` and `make test-emulator-performance`, and add a "Baseline" column of the measured numbers to ADR 0029 §4.
- [ ] **Step 5: Commit** `blocks: measurement bench, baseline numbers, timing out of validation`.

### Task 2: Faster loops for the five operations

**Files:**
- **Microcode:**
  - `microcode/native/block-entry.uasm`;
  - `block-transfer.uasm`, split into `block-word.uasm`, `block-byte.uasm`, `block-port.uasm` and `block-chunk.uasm` (chunk end, refusal, completion).
- **Spec:** `spec/isa/native-v6.md`, a new "Block operation timing" section that replaces the v5.1 edge table, with the fault-report rule.
- **Tests:** `simulator/machine/native_block_test.odin`.

**Interfaces:**
- **Consumes:** Task 1's bench.
- **Produces:** the same instructions and stack effects. Only the edge counts change, along with the hard-fault operand rule (Global Constraints).

- [ ] **Step 1: Write the failing behaviour tests** in `native_block_test.odin`:
  - **Overlap.** MOVEW forward and backward across an overlap, for 1, 31, 32, 33 and 1,000 words, equals a reference `memmove` (Review Focus 3).
  - **MOVEB at every offset.** MOVEB at byte offsets 0 to 3 on each side equals the reference.
  - **Hard fault.** A MOVEW whose 40th destination word is unmapped faults. The stack then holds the operands of the chunk that started at word 32, and the fault address is the 40th word.
  - **Flagged refusal.** A refusal on OUTW returns the exact count left.
  - **Snapshot.** A snapshot taken on edge 50 of a 33-unit MOVEW and of a FILLB restores and finishes with the same memory (Review Focus 5).
- [ ] **Step 2: Run** `LC_ALL=C make test-native`. Expect FAIL on the hard-fault test only.
- [ ] **Step 3: Implement, measuring with `make bench-blocks` after each change.**
  - **The RAM-only path.** Entry checks whether both ranges are in RAM. That path issues back-to-back LOAD and STORE microwords, adds constant steps directly, and folds the count test into the step microword.
  - **The device path** keeps the refusal checks after each access.
  - **Progress** is written to the stack only in `block-chunk.uasm`.
- [ ] **Step 4: Refresh the spec, then validate.**
  - Copy the bench's new edges into the spec's timing table.
  - Run `LC_ALL=C make test`. Expect PASS.
  - Run `make test-emulator-performance` on its own and compare it with Task 1's baseline.
- [ ] **Step 5: Commit** `microcode: fast block loops; progress written at chunk ends`. Put the bench's before and after lines in the commit message.

### Task 3: Rectangle operations MOVER, FILLR and MOVEK

**Files:**
- **Microcode:** `microcode/native/block-rect.uasm` and `block-key.uasm`, plus dispatch entries for `46–48`.
- **Assembler and opcodes:**
  - `native/image.odin`, the opcode enum and its assert;
  - the native assembler and disassembler;
  - `compiler/opcode.h` and `compiler/asm_out.c`.
- **Spec:** `spec/isa/native-v6.md`, a "Rectangle operations" section with the descriptor table from ADR 0029 §2 and its edge table.
- **Bench:** rectangle rows in `tools/blockbench`.
- **Tests:**
  - `simulator/machine/native_rect_test.odin`;
  - `native-blocks.sh` round-trips for the three mnemonics.

**Interfaces:**
- **Consumes:** Task 2's `block-chunk.uasm` completion and refusal routines.
- **Produces:**
  - opcodes `46` MOVER, `47` FILLR and `48` MOVEK, with stack effect `desc → result`;
  - the 8-word descriptor, laid out exactly as in ADR 0029 §2;
  - result 0 when done, or a positive count of units outstanding after a flagged refusal.

- [ ] **Step 1: Write the failing behaviour tests** in `native_rect_test.odin`:
  - **Copy, both paths.** MOVER of 320 × 240 from RAM to RAM equals a reference loop, on both the word path and the byte path (width 321).
  - **Fill.** FILLR of 17 × 5 at an odd address equals the reference.
  - **Keyed copy.** MOVEK with key `0` leaves destination bytes under source zeros untouched.
  - **Interrupts.** An IRQ every 100 edges during a 64 × 64 MOVER still gives the reference result, including when it lands exactly at a row end (Review Focus 1).
  - **Sealed page.** MOVER into the draw page while a flip is pending behaves as a plain store to that page does, and the descriptor's progress fields name the first unwritten unit's chunk (Review Focus 2).
  - **Degenerate rectangles.** Width 0 or rows 0 returns 0 with nothing written. A stride smaller than the width traps with reason 15, and so does a rectangle overlapping the data-stack homes (Review Focus 4).
  - **Snapshot.** A snapshot inside a MOVEK chunk restores and finishes identically (Review Focus 5).
- [ ] **Step 2: Run** `LC_ALL=C make test-native`. Expect FAIL.
- [ ] **Step 3: Implement, measuring the rectangle rows with `make bench-blocks`.**
  - **Validation** happens once, at entry, and checks the first and last row of each rectangle against RAM or one device window.
  - **Rows** use Task 2's word or byte loop. The row step adds the stride minus the width.
- [ ] **Step 4: Refresh the spec, then validate.** Copy the bench's rectangle edges into the spec table, and run `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `microcode: MOVER, FILLR and MOVEK rectangle operations`, with the bench lines in the message.

### Task 4: C access, the arch header and the libc retune

**Files:**
- **Compiler:** `compiler/builtins.c`, adding `__builtin_mover`, `__builtin_fillr` and `__builtin_movek`, each `unsigned (void *desc)`.
- **Arch header:** `system/include/cons32_block.h` (new).
- **libc:** `compiler/runtime/profile/memory.c`, for the crossover constants.
- **Tests:** `tests/kernel/programs/blockrect.c` (new), run by a new `tests/integration/kernel/block_rect.sh` in `test-block-access`.

**Interfaces:**
- **Consumes:** Task 3's opcodes and descriptor.
- **Produces:**
  - **`Cons32Rect`**, a struct whose 8 fields match the descriptor words in order;
  - **`int32_t cons32_copy_rect(Cons32Rect *r)`**, **`int32_t cons32_fill_rect(Cons32Rect *r)`** and **`int32_t cons32_copy_rect_key(Cons32Rect *r)`**, each returning the operation's result;
  - **`void cons32_rect_set(Cons32Rect *r, void *dst, const void *src, uint32_t dst_stride, uint32_t src_stride, uint32_t width, uint32_t rows)`**, which zeroes word 6.

  These are static inline functions in the header, so programs never name a builtin.

- [ ] **Step 1: Write the failing test.** `blockrect.c`, run under the kernel, copies a 64 × 48 RAM sprite onto a RAM surface with `cons32_copy_rect_key` and checks the bytes.
- [ ] **Step 2: Run** `LC_ALL=C make test-block-access`. Expect FAIL.
- [ ] **Step 3: Implement.** Run `make bench-libc-profile`, a measurement and not a test, and set `COPY_MIN`, `OVERLAP_MIN` and `FILL_MIN` from the crossover it prints.
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `c: rectangle builtins, cons32_block.h, libc crossovers retuned`.

### Task 5: Record the results

**Files:**
- `docs/adr/0029-fast-block-operations.md`, adding a "Measured" column and the host numbers;
- `README.md`, if it lists ISA v6 operations.

- [ ] **Step 1: Run the benches.** Run `make bench-blocks`, `make test-emulator-performance` and `make bench-console` on the owner's Mac, idle and not in parallel with other work.
- [ ] **Step 2: Record the results** in ADR 0029: the measured edges against each target, the host ms per MiB before and after, and the guest MHz before and after. Record any target that was missed, with its reason.
- [ ] **Step 3: Run** `LC_ALL=C make test-all`. Expect PASS, apart from the known test-core jq 1.6 failure on main, which is recorded in the branch summary.
- [ ] **Step 4: Commit** `blocks: measured results in ADR 0029`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
