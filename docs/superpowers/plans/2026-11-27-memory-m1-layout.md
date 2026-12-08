<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Memory Plan M1: Fixed Ends and One Pool — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement [ADR 0016](../../adr/0016-memory-layout.md). RAM size becomes a board setting, read from a register. The shims are low, the kernel and stacks sit at the top of RAM, and one page pool lies between them. Program heaps grow as per-task buddy pools over page runs.

**Architecture:**
- **Hardware.** The hardware model and the Odin hosts take the RAM size at run time, and a read-only `RAM_SIZE` device reports it.
- **ISA.** Native ISA v4 is a new C32N version whose reset layout comes from `RAM_SIZE`.
- **Boot.** The kernel becomes one relocatable ELF object. A C32N v4 boot stage carries it, places it at the top of RAM, relocates it and jumps to it.
- **Kernel memory.** The kernel's memory map, pool, loader and heaps move to the ADR's layout.
- **Unchanged.** v1–v3 images, snapshots and their timing behave as today.

**Tech Stack:** C17 (hardware model), Odin (machine, hosts, MCP, debugger), microcode `.uasm`, C (kernel, compiler and runtime, in the compiler subset), POSIX sh tests.

**Spec:** [ADR 0016](../../adr/0016-memory-layout.md). Also read the files the change supersedes: `spec/abi/kernel-v1.md`, `spec/isa/native-v2.md` and `native-v3.md`, `spec/bus/memory-v3.md`, `spec/devices/mmio-v4.md`, the newest `spec/snapshots/format-v*.md`, the newest `spec/abi/c-odin-v*.md` and `spec/abi/elf-v1.md`.

## Global Constraints

- **Process:**
  - Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0016 before each task.
  - `LC_ALL=C make test` and `make test-desktop` pass at every commit.
  - The compiler, `ld` and `make` stay inside the compiler subset and keep passing their self-checks.
- **Old versions are frozen.** v1–v3 native images and v1–v7 snapshots behave exactly as today, timing included. Tests of them change only where they name kernel addresses. New behaviour goes in new spec files: bus memory v4, peripherals v5, native ISA v4, snapshot v8, C–Odin ABI v10 and kernel interface v2. Each older file gets a one-line pointer to its successor.
- **RAM size:**
  - A multiple of 1 MiB, from 16 MiB to 256 MiB, with a default of 16 MiB (*ruling*: 256 MiB bounds the emulator's allocation and the snapshot size).
  - Hosts take `--ram-mib N`; the monitor, the desktop and MCP all accept it. A value outside the range is a usage error.
  - The constant `CONS32_RAM_BYTES` becomes the default and the minimum, not the size.
- **`RAM_SIZE`:**
  - A read-only full word at `F005D000` holding the size in bytes.
  - Any other offset in `F005D000–F005DFFF`, any write and any partial-lane access return ERROR.
  - RAM is `00000000` to `RAM_SIZE − 1`, and an access at `RAM_SIZE` or above, below the device window, returns ERROR.
- **Native v4 reset layout.** Let `T` be the RAM size:

  | Register | Value |
  | --- | --- |
  | DS_LIMIT | `T − 200000h` |
  | DS_BASE, DSP | `T − 100000h` |
  | RS_LIMIT | `T − 100000h` |
  | RS_BASE, RSP, FP | `T` |
  | A3, A7, A9, M9 | `T − 200000h`, all equal, so the pair heap is empty and `CONS` traps with reason 5 |

  - A14–A17 copy the limits and bases, as in v2.
  - A v4 image loads at 0 and must end at or below `T − 200000h`; otherwise the load fails with a message that names both sizes.
  - The v4 header starts `43 33 32 4e 04 00 00 00`.
  - Opcodes, trap reasons and trap delivery are those of v3.
- **Kernel memory map (kernel interface v2):**

  | Range | Use |
  | --- | --- |
  | `00000000–00000FFF` | Null page, every word `FFFFFFFF` |
  | `00001000–000010FF` | Info block |
  | `00002000–00003FFF` | Shim block, 1,024 × 8 bytes |
  | `00004000` to `__kernel_start` | Page pool, 4 KiB pages |
  | `__kernel_start` to `T − 200000h` | Kernel text, data, BSS, then a 1 MiB system heap, rounded up to a whole page |
  | `T − 200000h` + 16 KiB·i | Data-stack slot i, 64 slots |
  | `T − 100000h` + 16 KiB·i | Return-stack slot i, 64 slots |

- **Info block v2.**
  - Offsets 0–39 are as in v1, except that the version word is 2.
  - New words:

    | Offset | Field |
    | --- | --- |
    | 40 | Pool start, `00004000` |
    | 44 | Pool end, `__kernel_start` |
    | 48 | RAM size |
    | 52 | Shim block start, `00002000` |

  - Offsets 56–255 are 0.
  - Host tools find the layout through the info block, never through constants, except the fixed info-block address `00001000`.
- **Layout names a kernel object imports:** `__kernel_start`, `__bss_start`, `__bss_end`, `__heap_start` and `__heap_end`. The boot stage defines them when it relocates the kernel. No other undefined symbol is allowed in the kernel object.
- **Pool allocation:**
  - Code blocks and temporary file buffers take the lowest run of pages that fits.
  - Heap runs take the highest.
  - The pool bitmap is sized for 256 MiB.
- **`PagesTake` and `PagesGive`:**
  - **`U32 PagesTake(U32 pages)`** returns the base of a new run owned by the calling task. It returns 0 for 0 pages, when no run fits, or when the task already holds 64 runs.
  - **`U0 PagesGive(U32 base)`** returns one of the caller's runs. A base that is not the caller's run ends the task with exit code -11, a new `KERR_BAD_RUN`.
  - Every run a task still holds is freed when it ends.
- **Buddy heap:**
  - **Blocks:** powers of two from 16 bytes, each with an 8-byte header holding its order and a free bit.
  - **Roots:** an arena of any page count is split into power-of-two roots.
  - **First arena:** the task's start heap, `heap_pages` or `__cc_heap_pages`, 16 pages by default.
  - **Growth:** each new arena doubles the last, from 64 KiB up to 1 MiB, then 1 MiB at a time.
  - **Large requests:** a request over 512 KiB gets its own exact page run, which `free` returns at once.
  - **Returning arenas:** an arena other than the first goes back with `PagesGive` when it becomes wholly free.
  - **Failure:** `malloc` returns NULL when `PagesTake` fails.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **A board with more RAM.** A 32 MiB and a 64 MiB machine boot the kernel and run the shell. The kernel sits at the top, the info block reports the size, and the pool covers the difference.
2. **The owner's 8 MiB case.** On the 16 MiB board, one program allocates 8 MiB in pieces just under 64 KiB, writes every piece and checks it back, then exits. Afterwards the pool's used pages return to what they were before it ran. An 8 MiB program fits when its requests are not just over a power of two: with its 8-byte header an exact 64 KiB request takes a 128 KiB block, so 128 × `malloc(65536)` needs 16 MiB of blocks. A second program does exactly that: `malloc` returns NULL part of the way, the program lives and exits normally, and the pool returns to its baseline.
3. **Fragmentation is reported, not hidden:**
   - `PagesTake` larger than the largest free run returns 0, and the task lives.
   - `malloc` then returns NULL.
   - `MemInfo`'s largest free run matches the bitmap.
4. **Snapshots across sizes:**
   - A v8 snapshot saved at 32 MiB restores at 32 MiB.
   - Restoring it at 16 MiB fails with a message that names both sizes.
   - A v7 snapshot still restores at 16 MiB.
5. **Teardown.** A task killed in the middle of growing (`TaskKill` from another task) returns every run. The bitmap's used count goes back to its baseline.

---

### Task 1: RAM size at run time and the `RAM_SIZE` register

**Files:**
- **Hardware model:**
  - `hardware/include/cons32.h`: the ABI version goes to 10, and `CONS32_RAM_BYTES` becomes the minimum.
  - `hardware/memory/bus.c`: the RAM size becomes a parameter.
  - `hardware/devices/bus.c`, `internal.h` and a new `ram_size.c`.
  - `hardware/devices/devices.c`: validation.
- **Odin:**
  - `simulator/bindings/cpu.odin`.
  - `simulator/machine/machine.odin`, `debug.odin`, `kernel_view.odin`, `native.odin` and `snapshot.odin`: v8.
  - The host options: `simulator/monitor/options.odin`, `simulator/desktop/main.odin` and `mcp/main.odin`.
- **Specs:** `spec/bus/memory-v4.md`, `spec/devices/mmio-v5.md`, `spec/snapshots/format-v8.md` and `spec/abi/c-odin-v10.md`.
- **Tests:** `tests/components/*`, the Odin machine tests and README.

**Interfaces:**
- **Produces:**
  - `cons32_memory_cycle` takes the RAM size in bytes as a new parameter after `rom`.
  - The device state holds the RAM size, set by `cons32_devices_reset(devices, ram_bytes)`.
  - `machine.Machine` has `ram_bytes: u32`, with `machine.init(..., ram_bytes)` defaulting to 16 MiB.
  - Snapshot v8 is v7 plus a RAM-size word right after the header, with RAM of that length.

- [ ] **Step 1: Write failing tests.**
  - A machine with 32 MiB reads `02000000` from `F005D000`.
  - A write to `F005D000`, a read at `F005D004` and a byte-lane read each give `Memory_Error`.
  - At 32 MiB, `01FFFFFC` is RAM and `02000000` faults. At 16 MiB, `01000000` still faults, as today.
  - Snapshot v8: save and restore at 32 MiB round-trips, and a restore into a 16 MiB machine fails, naming `33554432` and `16777216`. A v7 file restores at 16 MiB.
  - `--ram-mib 15`, `--ram-mib 257` and `--ram-mib 17.5` are usage errors. `--ram-mib 32` works in the monitor, the desktop and MCP.
- [ ] **Step 2: Run** `make test`. Expect the new tests to FAIL.
- [ ] **Step 3: Implement.** Thread the size through C and Odin, and replace every fixed `cpu.RAM_BYTES` bound with the machine's size.
- [ ] **Step 4: Run** `LC_ALL=C make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 5: Commit** `hardware: RAM size at run time and the RAM_SIZE register`.

### Task 2: Native ISA v4 and `--isa=4`

**Files:**
- **Microcode:** `microcode/native/init-v4.uasm` and `stack-v4.uasm`.
- **Machine:** the Makefile microcode targets, `native/image.odin` (version 4), `simulator/machine/native.odin` (`load_native`: v4 microcode and the size check), and the assembler and disassembler for `.version 4`.
- **Compiler:** `compiler/image.c` and `compiler/options.c` (`--isa=4`), and `compiler/runtime/start.c`. For `--isa=4` builds, the heap end is DS_LIMIT read at start, not `00C00000`.
- **Specs:** `spec/isa/native-v4.md` and `spec/abi/c-calling-v1.md` (the v4 layout row).
- **Tests.**

**Interfaces:**
- **Consumes:** Task 1's `RAM_SIZE` register and the run-time RAM size.
- **Produces:**
  - C32N v4.
  - `cons32cc --isa=4`.
  - For bare-metal v4 programs, the runtime heap from `__heap_start` to DS_LIMIT.

- [ ] **Step 1: Write failing tests.**
  - A v4 image on a 16 MiB machine starts with DSP `00F00000`, RSP `01000000`, DS_LIMIT `00E00000` and RS_LIMIT `00F00000`.
  - The same image on 32 MiB starts with DSP `01F00000`, RSP `02000000`, DS_LIMIT `01E00000` and RS_LIMIT `01F00000`.
  - `CONS` in a v4 image traps with reason 5.
  - A v4 image larger than `T − 200000h` fails to load, naming both sizes.
  - A C program built with `--isa=4` that mallocs 10 MiB in 1 MiB pieces succeeds at 16 MiB, where `--isa=3` fails.
  - The v2 and v3 trace tests in `tests/integration/native.sh` pass unchanged.
- [ ] **Step 2: Run** `make test`. Expect FAIL.
- [ ] **Step 3: Implement.** The v4 reset microcode loads `RAM_SIZE` with a bus read and computes the table in Global Constraints.
- [ ] **Step 4: Run** `LC_ALL=C make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 5: Commit** `isa: native v4, layout from RAM_SIZE`.

### Task 3: The kernel as a relocatable object, and the boot stage

**Files:**
- **Shared relocation:** `kernel/reloc.c` and `kernel/reloc.h`. These hold `section_base` and `relocate` from `kernel/load.c`, plus symbol resolution through a resolver callback, `typedef uint32_t (*RelocResolve)(const char *name, void *ctx)`, which returns 0 for unknown. `kernel/load.c` uses it. `kernel/elf.c` is shared as it is.
- **Boot stage:** `boot/stage.c`. It is a v4 bare-metal program with no BSS of its own beyond what it declares. It is built with `cons32cc --compile-all --isa=4` together with `kernel/elf.c`, `kernel/reloc.c` and a generated `build/kernel_object.c`.
- **Generated object:** `build/kernel_object.c` holds `const uint32_t kernel_object_words[]` and `const uint32_t kernel_object_bytes`. A script, `scripts/words2c.sh`, makes it from `build/kernel.o` with `od`.
- **Kernel object:** the kernel sources compiled per file with `--isa=4 -nostart` and merged with `build/cons32-ld`.
  - `-nostart` object builds emit `__cc_entry` as `CALL _start; HALT`, so ld's one-entry rule holds and the boot stage jumps to `__cc_entry`.
  - `kernel/memory.c` takes the system heap from `__heap_start` to `__heap_end`.
- **Makefile:** `build/kernel.c32n` becomes the boot stage image, and the test and selfhost kernels follow the same recipe.
- **Docs:** `spec/abi/elf-v1.md` (the kernel object and the layout names) and README.

**Interfaces:**
- **Consumes:** Task 2's v4 images and `--isa=4`. ld from U2.
- **Produces:**
  - **Kernel location:** the kernel runs at `__kernel_start` = `T − 200000h − round_up(text + data + bss + 1 MiB, 4096)`. Its text starts there, followed by data and BSS, then `__heap_start` (8-byte aligned) and `__heap_end` = `__heap_start + 1 MiB`.
  - **Boot stage order:**
    1. Read `RAM_SIZE`.
    2. Parse the object, and check that its only undefined symbols are the five layout names.
    3. Copy the sections, zero BSS, then relocate.
    4. Jump to `__cc_entry` on the default v4 stacks.
  - **Boot stage failure:** any failure prints `boot: ` and a reason on the text console and halts with TOS `424F4F54` ("BOOT").

- [ ] **Step 1: Write failing tests.**
  - `make test-kernel` boots the new `build/kernel.c32n`. The info block, still at its v1 address in this task, shows the magic. `sym TaskRun` reports a shim. On 16 MiB, the target of the `TaskRun` export (MCP `symbol_lookup`) is above `00C00000`, inside the kernel's region.
  - At 32 MiB, that target is above `01C00000`, and the shell runs.
  - A kernel object with an extra undefined symbol makes the boot stage halt with `424F4F54` and print `boot: undefined symbol NAME`.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.** In this task the kernel's other constants stay as they are: info block at `003FFF00`, shims and code area at `00400000`, pool at `00800000`. The kernel then lives only in the old pair-heap region on 16 MiB, so nothing overlaps.
- [ ] **Step 4: Run** `LC_ALL=C make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 5: Commit** `boot: the kernel is an object, relocated to the top of RAM`.

### Task 4: The kernel memory map and the pool (kernel interface v2)

**Files:**
- **Kernel memory map:**
  - `kernel/kernel.h`: constants from the Global Constraints, with the slot bases computed from `RAM_SIZE` at boot.
  - `kernel/boot.c`: fill the null page, and use the new slot bases.
  - `kernel/info.c`: info block v2.
  - `kernel/symbols.c`: shims at `00002000`.
- **Pool and loader:**
  - `kernel/memory.c`: the pool from `00004000` to `__kernel_start`, the bitmap sized for 256 MiB, two-ended runs, and the largest free run.
  - `kernel/codearea.c`: removed. Code blocks become lowest-first page runs.
  - `kernel/load.c` and `kernel/unload.c`: the program file is read into a lowest-first temporary run, not `malloc`.
  - `kernel/args.c` and `kernel/fs.c`: `RAM_END` becomes the RAM size.
  - `kernel/slots.c`, `kernel/trap.c` and `kernel/taskinfo.c`.
- **Memory queries:**
  - `MemInfo`: `KMemInfo` gains `pool_largest_free_run` (pages), and its code-area words become the pool's code pages.
  - `TaskMem`: the code block in pages.
- **Shell:** `kernel/shell.c` and `system/shell/*`. The `peek`/`poke` bounds message names the real RAM range.
- **Host tools:**
  - `simulator/machine/kernel_view.odin` and `kernel_symbols.odin`.
  - `mcp/kernel.odin`.
  - `simulator/debugview/kernel.odin`.
  - Everything reads the layout from info block v2 at `00001000`.
- **Specs:** `spec/abi/kernel-v2.md`, with a pointer from kernel-v1.
- **Tests:** the kernel C tests, the Odin kernel-view and debugger tests, and the integration scripts with kernel addresses.

**Interfaces:**
- **Consumes:** Task 3's `__kernel_start` and the other layout names.
- **Produces:**
  - Info block v2.
  - `U32 pool_take_low(U32 pages)` and `U32 pool_take_high(U32 pages)`, both returning 0 for none.
  - `U32 pool_largest_run(void)`.
  - `PagesAlloc` stays as the high-end allocator for heaps, for the existing callers.

- [ ] **Step 1: Write failing tests.**
  - After boot, words `00000000–00000FFC` are `FFFFFFFF`, and a call through a NULL function pointer kills the task with reason 8.
  - The info block at `00001000` has version 2, and its words at offsets 40–52 match the layout on 16 MiB and on 32 MiB.
  - The first export's shim is at `00002000`.
  - A program's code block is the lowest free run, and its heap the highest.
  - Loading a 5 MiB program file works. The old system-heap path could not.
  - `MemInfo`'s largest free run equals a bitmap scan after a sequence that leaves holes.
  - On 16 MiB, CC and LD run at the same time: one runs in the background with `&` while the other runs. Both finish with exit 0.
- [ ] **Step 2: Run** `make test`. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: memory map v2, one pool with two-ended runs`.

### Task 5: `PagesTake`, `PagesGive` and the buddy heap

**Files:**
- **Kernel:**
  - `kernel/heap.c`: a per-task run table of 64 entries, and teardown.
  - `kernel/exports.c`: `PagesTake` and `PagesGive` appended to the export order.
  - `kernel/include/kernel.h`.
- **Runtime:** `compiler/runtime/buddy.c` and `compiler/runtime/include/cons32.h`.
  - **The type:** `Cons32Buddy`.
  - **Calls:**

    | Call | Returns |
    | --- | --- |
    | `cons32_buddy_create(Cons32Buddy *, void *base, uint32_t pages, Cons32BuddyGrow grow, Cons32BuddyGive give)` | nothing |
    | `cons32_buddy_alloc(Cons32Buddy *, size_t)` | `void *` |
    | `cons32_buddy_free(Cons32Buddy *, void *)` | nothing |
    | `cons32_buddy_realloc(Cons32Buddy *, void *, size_t)` | `void *` |
    | `cons32_buddy_usage(const Cons32Buddy *, uint32_t *total, uint32_t *used)` | nothing |

  - **Callback types:** `typedef uint32_t (*Cons32BuddyGrow)(uint32_t pages)` returns a run base or 0. `typedef void (*Cons32BuddyGive)(uint32_t base)`.
- **Kernel heaps:** task heaps use the buddy. The system heap keeps `cons32_heap_*`. Bare-metal programs keep today's allocator.
- **Specs:** `spec/abi/kernel-v2.md` (the calls, `KERR_BAD_RUN` -11, the heap rules) and `spec/abi/elf-v1.md` (`__cc_heap_pages` is a start size).
- **Tests:**
  - host unit tests of `buddy.c` in `tests/runtime/`;
  - kernel tests;
  - `tests/kernel/programs/grow.c`.

**Interfaces:**
- **Consumes:** Task 4's `pool_take_high` and `pool_largest_run`.
- **Produces:** the two calls and the buddy heap.

- [ ] **Step 1: Write failing tests.**
  - Buddy unit tests:
    - a 20-byte block uses 32;
    - freeing buddies merges them back into the root;
    - a 768-page arena is two roots, 512 and 256;
    - growth requests 16, 32, 64, 128 and 256 pages, then 256 at a time;
    - a 600 KiB request takes its own 150-page run, and `free` gives it back at once;
    - a wholly free non-first arena is given back;
    - a failing grow makes `alloc` return NULL;
    - `realloc` keeps the contents.
  - Kernel:
    - `PagesTake(0)` gives 0;
    - a 65th run gives 0;
    - `PagesGive` of a foreign base ends the task with -11;
    - a task holding 10 runs that is killed returns every page.
  - GROW: the Review Focus 2 program (8 MiB in 64 KiB pieces, checked, pool back to baseline afterwards), and the Review Focus 5 kill-mid-growth test.
- [ ] **Step 2: Run** `make test`. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: growing task heaps, PagesTake and PagesGive`.

### Task 6: Heap requests, self-host and the docs

**Files:**
- `compiler/heap_cons32.c`, `tools/ld/heap_cons32.c` and `tools/make/heap_cons32.c`.
- `tests/integration/kernel/cc_ld.sh`.
- `tests/integration/selfhost.sh`.
- README and `system/README.TXT`.
- ADR 0016 (status unchanged; add an Implemented note that points to this plan).

**Interfaces:**
- **Consumes:** everything above.

- [ ] **Step 1: Measure.** Run CC on its largest source and LD on CC's link, starting with 16 pages, and record each peak heap. Then set each `__cc_heap_pages` to 64 pages or the measured first-arena need, whichever is smaller (*ruling*: starting small is the point of growing heaps). Update `cc_ld.sh`'s heap assertions.
- [ ] **Step 2: Run** `make test-selfhost`. Expect PASS, with byte-identical objects and CC. Record the clocks and the wall time in README.
- [ ] **Step 3: Run** `LC_ALL=C make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 4: Commit** `memory: small start heaps; self-host on the new layout`.

### Task 7: Full kernel symbols in the debugger and MCP

The owner asked for this after seeing the debugger label internal kernel code as `abort+84`: the host tools know only the kernel's exports, so every non-exported function is named after the nearest export below it.

**Files:** `simulator/machine/kernel_symbols.odin` (and a new file for reading an ELF symbol table if that file nears its limit), the host options (`simulator/monitor/options.odin`, `simulator/desktop/main.odin`, `mcp/main.odin`), `mcp/kernel.odin`, the debug view's symbol resolution, README, and tests.

**Interfaces:**
- **Consumes:** Task 3's kernel object `build/kernel.o` (its `.symtab` keeps local symbols), and Task 4's info block v2, whose word at offset 44 is `__kernel_start`.
- **Produces:**
  - Hosts take `--symbols FILE`, an ELF v1 object. When the running kernel's info block is v2, every `STT_FUNC` and `STT_OBJECT` symbol of `.text`, `.data` and `.bss`, local or global, is placed at `__kernel_start` plus its section's offset in the kernel's layout plus its value. The layout is the boot stage's, from `kernel/reloc.c`'s rules.
  - Resolution order for an address: a full-table symbol of the kernel region (the nearest at or below it, within the region), then the exports as today. A symbol name lookup (`mem NAME`, `break NAME`, MCP `symbol_lookup`) finds full-table names too.
  - Without `--symbols`, or with an info block v1, behaviour is as today. A file that is not a valid ELF v1 object is a usage error that names the file.
  - Makefile targets and README commands that start the desktop or MCP on `build/kernel.c32n` pass `--symbols build/kernel.o`.

- [ ] **Step 1: Write failing tests.**
  - With `--symbols build/kernel.o`, an address inside the kernel's idle loop or scheduler resolves to that static function's name, not `abort+N`. Check two such names chosen from `build/kernel.o`.
  - `break` on a static kernel function name stops there.
  - Without `--symbols`, the same address resolves as before.
  - A text file passed as `--symbols` is a usage error.
- [ ] **Step 2: Run** `make test`. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 5: Commit** `debug: full kernel symbols from the kernel object`.

### Task 8: A quick `make test`, with the slow suites behind `make test-all`

The owner asked for this: long runs are kept but opt-in. `make test-selfhost` already is. `make test` itself now takes about ten minutes.

**Files:** `Makefile` (the `test` target and a new `test-slow` and `test-all`), `AGENTS.md` (the Rules line on testing), README (the testing section), and `scripts/` if a timing helper is useful.

**Interfaces:**
- **`make test`:** `check` plus every suite that takes under 60 seconds on the owner's Mac (*ruling*: 60 s per suite). It is the per-commit gate, as now.
- **`make test-slow`:** the suites over 60 seconds. Expected candidates: `test-kernel`, `test-sound-software`, and the slow parts of the kernel integration scripts, such as `cc_ld.sh` and `pool.sh`. When a suite is part fast and part slow, split it into two targets rather than dropping coverage.
- **`make test-all`:** `test`, then `test-slow`, then `test-desktop`. It is run once before a branch is offered for merge, not after every commit.
- **`make test-selfhost`:** stays outside both and is run only when asked.
- **AGENTS.md:** "Run `make test` from the repository root before reporting work as done" becomes `make test` (and `make test-desktop` when desktop code changed) before every commit, and `make test-all` before a branch is offered for merge. `make test-selfhost` only on request.

- [ ] **Step 1: Measure.** Time each suite in `test` separately with `time make test-<name>`, after one warm build. Record the table in the report.
- [ ] **Step 2: Split** the targets by the 60-second rule. No suite and no test case is deleted; every one runs in exactly one of `test` and `test-slow`. Check that with a list of the suites before and after.
- [ ] **Step 3: Run** `time make test` and `time make test-all`. Expect PASS, and record both times in README.
- [ ] **Step 4: Commit** `build: quick make test; slow suites behind make test-all`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
