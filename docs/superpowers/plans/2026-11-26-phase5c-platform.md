<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Phase 5c Plan C1: Platform for the Kernel — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Everything the 5c kernel stands on, except the kernel itself: catchable faults in the CPU, trap delivery in a native ISA v3 microprogram, MCP machine-level debugging, ELF relocatable objects from `cons32cc`, and the FAT-simple disk format with its host tool.

**Architecture:** One additive CPU change (vector 7, a fault-address latch, M sources 28 and 29) becomes ABI v7 and snapshot v5. A third native microcode image, selected by C32N v3, turns microcode traps and vector 7 into delivery to a kernel handler through a trap frame. v1 and v2 images are untouched, byte for byte. MCP gains debug tools built on new `machine` package procedures. `cons32cc -c` writes an ELF32 subset that a host test linker relocates and runs. `cons32-disk` (Odin) owns the disk format until the kernel (Plan C2) implements it a second time.

**Tech Stack:** C17 hardware model, Odin hosts and tools, microassembly, the C99-subset compiler, POSIX sh tests.

**Spec:** [ADR 0011](../../adr/0011-phase5c-kernel.md). Plan C2 (kernel, ELF loader, shell, kernel-level MCP tools, end to end) follows this plan and consumes its interfaces.

## Global Constraints

- Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and the ADR before each task. `make test` (which runs `make check`) passes at every commit.
- Size limits: 300/400 lines per file, 60/100 per function, 120 columns. Split by responsibility; never cram.
- Hardware model: deterministic edges, caller-owned state, no heap or I/O. Validate all effects before committing a faulting edge.
- **v1 and v2 do not change.** `build/native-stack.c32u` and `build/native-stack-v2.c32u` stay byte-identical to their state at this plan's base commit, every existing test passes unchanged, and v2 trap clock counts are unchanged.
- Compiler sources stay in the subset (`make compiler-selfcheck`). Host access only through `compiler/sys.h`.
- Exact values, used verbatim:
  - ABI version 7. Snapshot format v5.
  - M source 28 = `FAULT_ADDRESS`, M source 29 = `IR_ADDRESS`.
  - Vector 7 = native-mode `Memory_Error`.
  - C32N v3 header `43 33 32 4e 03 00 00 00`, same layout and size limit as v2. Assembly `.version 3`.
  - `SETTVEC` = opcode `3C`, stack effect `frame handler → —` (handler on top). Trap reason 12 = bus error.
  - ELF: `ELFCLASS32`, `ELFDATA2LSB`, `ET_REL`, `e_machine` = `0xC032` (unofficial, recorded in the spec). One relocation type `R_CONS32_32` = 1 in `SHT_REL` sections, addend in place.
  - Disk: 512-byte sectors, 16,384 of them. 8.3 names, uppercase on disk.
- Specs change with behaviour: new files `spec/abi/c-odin-v7.md`, `spec/snapshots/format-v5.md`, `spec/isa/native-v3.md`, `spec/abi/elf-v1.md`, `spec/disk/fat-v1.md`. Amend `spec/microarchitecture/processor-v1.md` and `spec/microcode/format-v1.md` in place, as 5a did for ABI v6. Update README's tables.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **A trap inside an interrupt handler** (IE already 0, on the interrupted task's stacks) delivers normally and the frame records IE = 0. Owner: Task 2.
2. **A trap while the data-stack buffer holds entries:** delivery spills them first, so the RAM image of the trapped stack is exact. Owner: Task 2.
3. **`memory_read` or `memory_write` outside RAM** (device range, ROM, unmapped, misaligned word access) is rejected with a clear error and no side effect. A device read would pop a FIFO. Owner: Task 3.
4. **An ELF data initializer holding `&array[3]`** produces a relocation whose in-place addend is 12 and which runs correctly at a nonzero base. Owner: Task 4.
5. **`cons32-disk` on a full disk, an oversize file, a non-8.3 name or a missing directory** fails with a clear message and leaves the image byte-identical. Owner: Task 5.

---

### Task 1: CPU amendment — vector 7, fault address, ABI v7, snapshot v5

**Files:**
- Modify: `hardware/cpu/{sequencer,units,fetch,stack,cpu,snapshot,snapshot_check}.c` and headers as the fault paths require, `hardware/include/cons32.h`
- Modify: `simulator/bindings/cpu.odin`, `simulator/machine/{machine,snapshot}.odin`
- Create: `spec/abi/c-odin-v7.md`, `spec/snapshots/format-v5.md`, `tests/components/cpu_fault_test.c`
- Modify: `spec/microarchitecture/processor-v1.md`, `spec/microcode/format-v1.md`, `microcode` assembler tables for the new M source names, `tests/components/cpu_main.c`, README

**Interfaces:**
- Produces: `CONS32_ABI_VERSION` 7. M sources `FAULT_ADDRESS` (28) and `IR_ADDRESS` (29) in the microassembler. Observe signal `CONS32_FAULT_ADDRESS`. A new ABI call `bool cons32_cpu_stack_buffer(const void *cpu, uint32_t index, uint32_t *value)` returns on-chip data-stack entry `index` (0 = TOS) and false past the buffer depth. RAM belongs to the host, so Task 3 merges these entries with the RAM part of the stack.

- [ ] **Step 1: Write failing component tests** in `cpu_fault_test.c`, using the existing harness:
  - `fault_own_load_enters_vector7`: native mode, a LOAD of `01000000` → micro-PC 7 on the next edge, phase not Faulted, `FAULT_ADDRESS` = `01000000`, the faulting microword's effects suppressed.
  - `fault_poisoned_prefetch_enters_vector7`, `fault_stack_fill_enters_vector7`: the same for the other two `Memory_Error` sources, with the latched address of the failing access.
  - `fault_outside_native_mode_still_faults`: microcode-only program → phase Faulted, `Memory_Error`, as before.
  - `fault_other_faults_unchanged`: `Dispatch_Missing` and `Micro_Trap` still stop the machine in native mode.
  - `m_source_29_reads_ir_address` and `m_source_28_reads_latch`.
  - `snapshot_v5_round_trip_keeps_latch`, and v4 snapshots are rejected with the existing version error.
- [ ] **Step 2: Run** `make test-core`. Expected: the new tests fail; everything else passes.
- [ ] **Step 3: Implement.** In native mode, each `Memory_Error` site replaces the fault with "next micro-address 7" under the same suppression rules the stack vectors use, and latches the failing address. Outside native mode nothing changes. Add the latch to the CPU state, observe, snapshot v5 (field by field, version bump, `snapshot_check` validation). Write the two spec files and amend the processor and microcode specs, stating the edge on which vector 7 is entered and that the latch holds the last failing address until the next one.
- [ ] **Step 4: Run** `make test` and `make test-desktop`. Expected: PASS. Confirm the two existing microcode images are byte-identical to the base commit (`cmp` against images built from the base).
- [ ] **Step 5: Commit** `cpu: vector 7 for native-mode Memory_Error, fault address latch, ABI v7`.

### Task 2: Native ISA v3 — trap delivery and SETTVEC

**Files:**
- Create: `microcode/native/stack-v3.uasm`, `microcode/native/init-v3.uasm`, `microcode/native/trap.uasm`, `spec/isa/native-v3.md`, `simulator/machine/native_trap_test.odin`
- Modify: the microassembler (one small feature, below), `toolchain/native/*.odin` (`.version 3`, opcode 3C), `simulator/machine/native.odin` (`HEADER_V3`, load the v3 image), `Makefile` (`build/native-stack-v3.c32u`), README

**Interfaces:**
- Consumes: vector 7 and M sources 28/29 from Task 1.
- Produces, pinned in `spec/isa/native-v3.md`:
  - Scratch A18 = trap frame address, A19 = trap handler address (0 = none). Every v2 convention holds.
  - **Trap frame**, word offsets in bytes: `0` STATUS (0 free, 1 busy), `4` REASON, `8` PC (`IR_ADDRESS`), `12` NPC, `16` DSP, `20` RSP, `24` FP, `28` DS_LIMIT, `32` DS_BASE, `36` RS_LIMIT, `40` RS_BASE, `44` IE, `48` FAULT_ADDRESS (0 unless reason 12). Kernel-supplied trap stack: `52` DS_LIMIT, `56` DS_BASE, `60` DSP, `64` RS_LIMIT, `68` RS_BASE, `72` RSP. Size 76 bytes.
  - **Delivery**, for reasons 1–12 when A19 ≠ 0: if STATUS = 1, `TRAP` with the new reason (double fault, the frame keeps the first trap). Otherwise set STATUS = 1, write offsets 4–48, `SPILL`, load the trap stack from 52–72 in the task-switch order of native ISA v2, set FP = the new RS_BASE, clear IE, NPC ← A19. The handler starts with an empty data stack. With A19 = 0 every trap halts as `TRAP n`, as in v2. The kernel clears STATUS when it has consumed the frame.
  - `SETTVEC` pops handler then frame into A19 and A18 with no check.

- [ ] **Step 1: Write failing machine tests** in `native_trap_test.odin`, each a `.version 3` source assembled in the test:
  - `trap_halts_without_handler`: DIV by zero → halt with trap reason 9, exactly as a v2 image.
  - one delivery test per reason 1–11 plus 12 (LOAD from `01000000`), each checking REASON, PC = the trapping opcode's address, the saved registers, the handler running on the trap stack with IE = 0.
  - `trap_stack_overflow_delivers`: a push at DS_LIMIT delivers (the handler is not on the full stack).
  - `trap_spills_buffer`: the trapped stack's RAM words equal the values pushed before the trap (Review Focus 2).
  - `trap_in_interrupt_handler`: a trap inside a vector 6 handler delivers with frame IE = 0 (Review Focus 1).
  - `double_fault_halts`: a trap in the handler before it clears STATUS halts, and the frame still holds the first trap.
  - `v2_image_unchanged`: the v2 trap tests' clock counts and the v2 image bytes match the base commit.
- [ ] **Step 2: Run** `make test`. Expected: the new tests fail.
- [ ] **Step 3: Implement.** The shared handler sources raise traps with `TRAP n` and `IF cond TRAP n`. Add the smallest microassembler feature that lets one source assemble `TRAP n` unchanged for the v1 and v2 images and as a jump to `trap_n` in the v3 image (for example a per-image directive that maps trap reasons to labels), with microassembler tests. No handler source is copied. `trap.uasm` holds the stubs and the delivery routine; vectors 1–5 and 7 of the v3 image jump to it. Add `.version 3` and `SETTVEC` to the native assembler and disassembler, and `HEADER_V3` to `load_native`.
- [ ] **Step 4: Run** `make test`. Expected: PASS, with the v1 and v2 microcode images byte-identical to the base commit.
- [ ] **Step 5: Commit** `native: ISA v3 trap delivery and SETTVEC`.

### Task 3: MCP machine-level debugging

**Files:**
- Create: `simulator/machine/debug.odin`, `simulator/machine/debug_test.odin`, `mcp/debug.odin`
- Modify: `mcp/tools.odin` (split the tool table and dispatch so neither file passes the soft limit), `tests/integration/mcp.sh`, README

**Interfaces:**
- Consumes: `cons32_cpu_stack_buffer` and `CONS32_FAULT_ADDRESS` (Task 1), the trap frame layout (Task 2).
- Produces in package `machine`:
  - `read_memory(m, address, count, width) -> ([]u32, Debug_Error)`, `write_memory(m, address, values, width) -> Debug_Error`. RAM only, `00000000–00FFFFFF`. Width 1 or 4. Word accesses need alignment. Count 1–256.
  - `step_native(m) -> Run_Result`: run until NATIVE_COUNT increases, a halt or a fault, at most 1,000,000 clocks.
  - `set_breakpoint(m, address) -> bool`, `clear_breakpoint(m, address) -> bool`, at most 16, word-aligned addresses. A breakpoint hits on the edge a NATIVE dispatch consumes an opcode at that address.
  - `run_until(m, clocks) -> Run_Result`: run until a breakpoint, halt, fault or the budget, 1 to 50,000,000 clocks. Returns which.
  - `read_data_stack(m, max) -> []u32` (on-chip entries then RAM up to DS_BASE, at most 256) and `frame_chain(m, max) -> []Frame{fp, return_address}` walking saved FP at `[FP]` and the return address at `[FP+4]`, at most 64, stopping at RS_BASE or an invalid FP.
- MCP tools: `memory_read`, `memory_write`, `step_native`, `breakpoint_set`, `breakpoint_clear`, `run_until`, `stack_read`. `cpu_inspect` gains `fault_address`, `ir_address`, `trap_frame` (A18), `trap_handler` (A19) and, when A18 ≠ 0 and STATUS = 1, the decoded frame.

- [ ] **Step 1: Write failing tests.** `debug_test.odin`: read/write round trip in both widths; rejection of `F0000000`, `01000000`, a misaligned word and a count of 257 with no state change (Review Focus 3); `step_native` advances exactly one instruction over `LIT`, `ADD` and a `DIV`; a breakpoint on an operand word never hits; `run_until` stops at a breakpoint inside a loop on the right iteration; stack and frame reads across a spilled and an on-chip stack. `mcp.sh`: one JSON-RPC exchange per new tool, including an error reply.
- [ ] **Step 2: Run** `make test`. Expected: the new tests fail.
- [ ] **Step 3: Implement** the procedures and tools. Replies obey the existing oversize-reply guard.
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `mcp: machine-level debugging tools`.

### Task 4: ELF relocatable objects from `cons32cc -c`

**Files:**
- Create: `spec/abi/elf-v1.md`, `compiler/elf_out.c`, `compiler/elf_out.h`, `tests/compiler/elflink/main.c` (host test linker, plain C17, not compiler source), `tests/compiler/run_elf.sh`
- Modify: `compiler/main.c` (`-c`), `compiler/codegen_start.c` (the object entry), `compiler/emit.c` only if the writer needs data the list lacks, `Makefile`, `tests/compiler/run.sh`, README

**Interfaces:**
- Consumes: the `Image` list of `compiler/emit.h` (`OPND_REF` operands and reference data words become relocations).
- Produces, pinned in `spec/abi/elf-v1.md`:
  - Sections: null, `.text` (instructions, list order), `.data` (initialized data words, list order), `.bss`, `.symtab`, `.strtab`, `.shstrtab`, `.rel.text`, `.rel.data`.
  - Every symbol with an assembly name is in `.symtab`. Static symbols are `STB_LOCAL`, the rest `STB_GLOBAL`. A referenced but undefined symbol is `SHN_UNDEF`. Its relocations name it.
  - The entry is the global function `__cc_entry`: it runs the top-level statements in file order, then `main` if defined, and returns main's value (or 0).
  - `-c` compiles only the inputs. No runtime file is added, so runtime functions are undefined symbols. `-c` with `-S` or `-E` is an error.
- `elflink`: `elflink -o out.c32n -base ADDR obj...`. It lays out each object's `.text`, `.data` and `.bss` from ADDR, resolves globals across objects, applies `R_CONS32_32`, and writes a C32N v2 image with a stub at 0 that does the setup `start.c` does before `main`, calls `__cc_entry` and halts with the result on TOS. It defines any symbol that `compiler/runtime/start.c` supplies to the runtime. An unresolved symbol is an error naming it.

- [ ] **Step 1: Write failing tests** in `run_elf.sh`: compile the runtime (`string.c malloc.c print.c console.c`) with `-c` once; then for every program in `tests/compiler/programs/`, build it with `-c`, link it with the runtime object at base `00100000` with `elflink`, run it, and require the same result as its C32N build. Plus: `readelf -h -S -r` (skip if absent) accepts every object; an object with `&array[3]` in a static initializer has an in-place addend of 12 and runs at the base (Review Focus 4); `-c -S` is rejected; an unresolved symbol makes `elflink` fail with its name.
- [ ] **Step 2: Run** `make test-compiler`. Expected: the new tests fail.
- [ ] **Step 3: Implement** `elf_out.c` (writer only, through `Buffer`), the `-c` path in `main.c`, `__cc_entry` in `codegen_start.c`, `elflink`, and the spec.
- [ ] **Step 4: Run** `make test`. Expected: PASS, including `compiler-selfcheck`.
- [ ] **Step 5: Commit** `compiler: ELF relocatable objects with -c`.

### Task 5: The FAT-simple disk format and `cons32-disk`

**Files:**
- Create: `spec/disk/fat-v1.md`, `toolchain/disk/{main,fat,directory,image}.odin`, `toolchain/disk/fat_test.odin`, `tests/integration/disk.sh`
- Modify: `Makefile` (`build/cons32-disk`, `test-disk` in `make test`), README

**Interfaces:**
- Produces, pinned in `spec/disk/fat-v1.md`:
  - Clusters are one 512-byte sector. Sector 0 is the boot block: bytes 0–3 `43 33 32 46` ("C32F"), a format version word of 1, the sector counts and positions of the table, root directory and data area, and the rest reserved for a boot loader.
  - The table is one 16-bit entry per cluster: 0 free, `FFFF` end of chain, `FFFE` reserved, otherwise the next cluster. 16,384 entries take 64 sectors.
  - A directory entry is 32 bytes: 8 + 3 name bytes padded with spaces, an attribute byte (bit 0 directory), reserved bytes, a 16-bit first cluster and a 32-bit size. A first name byte of 0 ends the directory, `E5` marks a deleted entry. The root directory has a fixed 32 sectors (512 entries). A subdirectory is a file of entries with `.` and `..`.
  - Names are uppercase on disk and compared case-insensitively. Paths use `/`.
- `cons32-disk IMAGE format | ls PATH | mkdir PATH | put HOSTFILE PATH | get PATH HOSTFILE | rm PATH`. `format` writes an 8 MiB image.

- [ ] **Step 1: Write failing tests.** `fat_test.odin`: format then list an empty root; put, get and compare files of 0, 1, 512, 513 and 100,000 bytes; nested `mkdir` and listing; `rm` frees the chain; refilling after `rm` reuses clusters. Errors leave the image byte-identical: full disk, a file larger than free space, a non-8.3 name, a missing directory, `rm` of a non-empty directory (Review Focus 5). `disk.sh` runs the binary through the same cases and checks exit statuses and messages.
- [ ] **Step 2: Run** `make test-disk`. Expected: FAIL.
- [ ] **Step 3: Implement** the tool and the spec. Writes go to a copy of the image that replaces the original only on success.
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `toolchain: FAT-simple disk format and cons32-disk`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
