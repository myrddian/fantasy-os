<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Phase 5c Plan C2: The Kernel — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A kernel written in C that boots into a HolyC32 console shell. It runs ELF programs from a FAT-simple disk under preemptive multitasking, kills a task that traps, writes a crash record, and lets an agent do all of it, and debug it, through MCP.

**Architecture:**
- **Kernel image:** `cons32cc` compiles the kernel to a C32N v3 image. The host loads it.
- **Kernel calls:** every kernel call a program makes goes through a shim (a `JMP` to the current function), and a symbol table maps names to shims.
- **Tasks:** each task has its own data and return stack slot and a heap made of pool pages. Tasks switch inside the timer handler, and the switch is a compiler intrinsic.
- **Traps:** a trap is delivered to the kernel's handler, which records the crash, kills the task and switches to the next one.
- **Programs:** the ELF loader links programs against the shims and places them in the code area.
- **Records for MCP:** the kernel keeps three documented records, which MCP reads: the info block, the crash record and the task table.

**Tech Stack:** C (the kernel) and HolyC32 (the shell and the layers above it), both compiled by `cons32cc`; Odin hosts (MCP, monitor, desktop, `cons32-disk`), POSIX sh tests driving MCP with `jq`.

**Spec:** [ADR 0011](../../adr/0011-phase5c-kernel.md). Plan C1 is merged on `main` (`814524d`): ABI v7, native ISA v3, MCP debugging, `cons32cc -c`, `cons32-disk`. Read `spec/isa/native-v3.md`, `spec/abi/elf-v1.md`, `spec/disk/fat-v1.md` and `spec/lang/holyc32-v1.md` before any task.

## Global Constraints

- Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0011 before each task. `make test` passes at every commit.
- **Languages by layer** (owner's decision, recorded in ADR 0011): the kernel is C in `kernel/` (`.c` and `.h`). Everything above it is HolyC32: the shell now, and later the REPL and Lisp runtime, in `system/` (`.HC`). Signatures in this plan use HolyC32 type names. In C they are `U0` = `void`, `U8` = `uint8_t`, `I32` = `int32_t`, `U32` = `uint32_t` and `Bool` = `bool`. The kernel API header `kernel/include/kernel.h` is plain C, so both C and HolyC32 programs can include it.
- Kernel and system sources fall under "CONS-32 software in C and HolyC32" in the coding standard: size limits 300/400 lines per file, 60/100 per function, 120 columns, and no catch-all files. `scripts/check-structure.sh` must scan `kernel/` and `system/` (Task 3 adds both).
- **Memory map** (pinned in `spec/abi/kernel-v1.md`):

  | Range | Use |
  | --- | --- |
  | `00000000–003FFEFF` | Kernel image, data, BSS, then the system heap |
  | `003FFF00–003FFFFF` | Kernel info block |
  | `00400000–007FFFFF` | Code area: the kernel shim block, then loaded programs |
  | `00800000–00BFFFFF` | Page pool, 1,024 pages of 4 KiB, for task heaps |
  | `00C00000–00DFFFFF` | Pair heap, reserved for 5e |
  | `00E00000–00EFFFFF` | Data stack slots: task slot i at `00E00000 + i·4000h`, 16 KiB each |
  | `00F00000–00FFFFFF` | Return stack slots: task slot i at `00F00000 + i·4000h`, 16 KiB each |

  Slot 0 is the kernel's idle task. This replaces the ADR's "stacks are pages from the pool": each task has one fixed slot per stack, and 64 slots match the 64-task limit. Task 3 amends ADR 0011 to say so.
- **Tasks:** at most 64, with ids 0–63, where id 0 is idle. Priorities are 0 system, 1 interactive and 2 background. A lower number runs first, with round robin within a level. Timer 0 period is 160,000 edges (10 ms at the nominal 16 MHz). `TimeMs` counts ticks × 10.
- **Kernel info block** at `003FFF00`, as little-endian words:

  | Offset | Field |
  | --- | --- |
  | 0 | Magic `43 33 32 4B` ("C32K") |
  | 4 | Version 1 |
  | 8 | Crash record address |
  | 12 | Task table address |
  | 16 | Task table capacity (64) |
  | 20 | Symbol table address |
  | 24 | Symbol count |
  | 28 | Symbol table capacity |
  | 32 | Current task id |
  | 36 | Tick count |

  The kernel writes the magic last at boot.
- **Crash record** (128 bytes):

  | Offset | Field |
  | --- | --- |
  | 0 | Sequence (bumped on every crash, 0 = none) |
  | 4 | Task id |
  | 8 | Task name, 16 bytes, NUL-padded |
  | 24 | Words 4–48 of the trap frame (REASON … FAULT_ADDRESS), 12 words |
  | 72 | Backtrace count |
  | 76 | Up to 13 return addresses |

- **Task table entry** (64 bytes each): id, state (0 free, 1 ready, 2 running, 3 blocked, 4 sleeping), priority, name (16 bytes), heap pages, entry address, exit code, parent id, then reserved.
- **Symbol table entry** (32 bytes each): name (24 bytes, NUL-padded), shim address, target address. A target of 0 means the symbol was withdrawn.
- **Shim:** two words, `JMP target`. Programs and kernel exports are reached only through shims.
- **Errors:** kernel calls return a negative `KErr` on failure. The code values are pinned in kernel-v1.md: -1 not found, -2 exists, -3 no space, -4 invalid, -5 I/O, -6 busy, -7 too many, -8 corrupt, -9 not a program, -10 unresolved symbol.
- The compiler's own sources stay in its subset (`make compiler-selfcheck`).
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **A task that traps inside a kernel call**, while the kernel holds interrupts off for the console or the disk, leaves no lock or device behind. The next disk command still works after a transfer the dead task never acknowledged. Owner: Tasks 4 and 5.
2. **A timer interrupt during `TaskYield`, `TaskSleep` or a switch** never re-enters the scheduler. Owner: Task 4.
3. **A program that imports a symbol nobody exports** fails to load with `-10` and a message naming the symbol. Its code-area block, pages and stack slot are all returned. Owner: Task 6.
4. **Pool, slot or code-area exhaustion** makes spawn and run fail with `-3` or `-7`, with no half-created task. Owner: Tasks 4 and 6.
5. **Text typed while a program runs** goes to that program, and reaches the shell again after it exits. A full input FIFO loses characters without hanging anything. Owner: Task 7.

---

### Task 1: Compiler support for the kernel

**Files:**
- Modify: `compiler/opcode.h`, `compiler/asm_out.c`, `compiler/image.c`, `compiler/main.c`, `compiler/holyc_parse.c` (or a new `compiler/holyc_context.c` if it grows), `spec/lang/holyc32-v1.md`, README
- Create: `tests/compiler/programs/` cases (`switch_ping_pong.c`, `switch_fresh.c`, `trap_handler.c`, `interrupt_c.c`)

**Interfaces:**
- **Produces `--isa=3`:**
  - It writes a C32N v3 header (`43 33 32 4e 03 00 00 00`) and allows `SETTVEC`.
  - The default stays v2.
  - Using a v3-only intrinsic without `--isa=3` is a compile error.
- **Produces `-nostart`:** it leaves out `runtime/start.c`. The program must define `_start` with start.c's contract.
- **Produces `OP_SETTVEC` (0x3C)** in the opcode enum and in the mnemonics, so `asm {}` and `-S` accept it.
- **C-mode builtins** for the kernel. They are reserved names, so standard C stays unchanged (the ADR 0010 anti-goal), and they are pinned in a new `spec/lang/c-builtins-v1.md`. Each is accepted in both dialects:
  - `void __builtin_setivec(void (*handler)(void))`: `SETIVEC`.
  - `void __builtin_ei(void)` and `void __builtin_di(void)`: `EI` and `DI`.
  - `__interrupt`, a function specifier for `void f(void)`, with the same code as HolyC32's `interrupt` (`ENTER`, body, `LEAVE`, `IRET`).
- **Produces `void __builtin_settvec(uint32_t *frame, void (*handler)(void))`:** `--isa=3` only. It pushes `frame`, pushes `handler`, then `SETTVEC`.
- **Produces `void __builtin_switch_context(uint32_t *save, uint32_t *load)`:**
  - **Context block:** 8 words in this order: DSP, RSP, FP, DS_LIMIT, DS_BASE, RS_LIMIT, RS_BASE, IE.
  - **Emitted shape:** `CALL Ls; JMP La; Ls: <switch body>; La:`.
  - **Switch body:**
    1. Stash `load` and `save` in a compiler-generated BSS pair, so the data stack is empty.
    2. If `save` ≠ 0: `SPILL`, then store the eight registers into `*save`. RSP already includes the return address `CALL` pushed.
    3. Load the new task's registers from `*load`, in the task-switch order of native ISA v2.
    4. If the loaded IE is 1, end with `IRET`; otherwise end with `RET`.
  - So a resumed task continues at `La` with its own IE.
  - A fresh context, built by the kernel with return stack `[entry]`, FP = RS_BASE, an empty data stack and IE = 1, starts at `entry` with interrupts on.
  - Pin the exact sequence in `c-builtins-v1.md`.

- [ ] **Step 1: Write failing tests.**
  - Compiler tests:
    - The `-S` output of `__builtin_settvec` shows `LIT`, `LIT`, `SETTVEC`.
    - `--isa=3` images start with the v3 header.
    - `__builtin_settvec` without `--isa=3` is rejected with a clear diagnostic.
    - `-nostart` without `_start` is rejected.
    - The `-std=c` leak check still passes: no builtin needs HolyC32 syntax.
    - An `__interrupt` function in C compiles to the same code as the HolyC32 `interrupt` equivalent.
  - Program tests, added to the existing compiler program harness (`tests/compiler/run_programs.sh`), which learns a per-program `--isa=3` option:
    - `switch_ping_pong`: two contexts alternate 100 times through `__builtin_switch_context` and each counts its turns. Both counts are 100, and each data stack is intact.
    - `switch_starts_fresh_context`: a hand-built context with IE = 1 starts at its entry with IE = 1.
    - `trap_handler_compiled`: a `--isa=3` C program installs a handler, divides by zero, and the handler records reason 9 and halts with a marker.
- [ ] **Step 2: Run** `make test-compiler` and the machine tests. Expected: the new cases FAIL.
- [ ] **Step 3: Implement.** Keep `image.c` the only place that writes the header, and pass it a version.
- [ ] **Step 4: Run** `make test`. Expected: PASS, including `compiler-selfcheck`.
- [ ] **Step 5: Commit** `compiler: --isa=3, -nostart and kernel builtins`.

### Task 2: File growth on disk, and disks in MCP and the desktop

**Files:**
- Modify: `spec/disk/fat-v1.md`, `toolchain/disk/*.odin`, `tests/integration/disk.sh`, `mcp/main.odin`, `simulator/desktop/main.odin`, `tests/integration/mcp.sh`, `Makefile`, README

**Interfaces:**
- **New spec operations:**
  - **`write PATH`** creates a file or replaces it.
    - If the name exists, the new chain is allocated lowest-free while the old chain is still allocated. The data is written, the entry's cluster and size are updated in its existing slot, and then the old chain is freed.
    - On failure nothing changes.
  - **`append PATH`** extends a file.
    - New clusters are allocated lowest-free and linked after the old end. The data is written, the last partial cluster first, and the size is updated last.
    - Appending to a missing file is `write`.
- **`cons32-disk`** gains `write HOSTFILE PATH` and `append HOSTFILE PATH`. `put` stays create-only.
- **`cons32-mcp IMAGE [--disk FILE]`:** it loads the medium as the monitor does, with the same validation. The medium is not written back.
- **`cons32-desktop [--once] [--disk FILE [--disk-out FILE]] PROGRAM`:** same loading. `--disk-out` writes the medium on exit, as the monitor does.

- [ ] **Step 1: Write failing tests.**
  - Odin tests:
    - `write` over an existing file reuses its directory slot and frees the old chain after the new one is written.
    - `append` across a cluster boundary, and an append of 0 bytes.
    - `write` and `append` on a full disk leave the image byte-identical.
    - Images from two command sequences that end in the same files are compared, to show the allocation rule.
  - `mcp.sh`: start `cons32-mcp` with a tiny native program and `--disk` set to a formatted image. The program reads sector 0 and halts with its first word, so the check is TOS `43333246`.
  - The `--disk` argument errors: missing file, wrong size.
- [ ] **Step 2: Run** `make test-disk test-mcp`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test` and `make test-desktop`. Expected: PASS.
- [ ] **Step 5: Commit** `disk: write and append; --disk for MCP and the desktop`.

### Task 3: Kernel core — boot, memory, exports and shims

**Files:**
- Create: `kernel/boot.c` (`_start`), `kernel/memory.c` (system heap bounds, page pool), `kernel/info.c` (the info block), `kernel/exports.c` (the export table), `kernel/symbols.c` (shims and the symbol table), `kernel/panic.c`, `kernel/kernel.h` (internal declarations), `kernel/include/kernel.h` (the public API header for programs), `spec/abi/kernel-v1.md`, `tests/integration/kernel.sh`
- Modify: `Makefile` (`build/kernel.c32n`), `scripts/check-structure.sh` (scan `kernel/`), `docs/adr/0011-phase5c-kernel.md` (the stack-slot amendment), README

**Interfaces:**
- **Build:** `cons32cc --isa=3 -nostart -I kernel/include -o build/kernel.c32n kernel/*.c`, with the runtime's other files added as usual.
- **Runtime replacements:** with `-nostart`, `kernel/boot.c` also defines `abort`, `exit` and `abs`, as start.c did.
- **Two builds:**
  - The real kernel includes `kernel/main.c`, whose `KernelMain` starts the shell (from Task 7; before that it idles).
  - The test kernel `build/kernel-test.c32n` replaces `kernel/main.c` with `kernel/test/*.c`. Its `KernelMain` runs the unit tests, prints `PASS name` or `FAIL name` per test, then halts with TOS `600D` if all passed and `BAD` otherwise.
  - `kernel.sh` runs the test kernel in the monitor (`--native`, `--disk`, `--disk-out`, `--text`, `--max-clocks`) and the real kernel in `cons32-mcp`.
- **Boot (`_start`):**
  1. Clear BSS.
  2. Run `cons32_heap_init(__heap_start, 0x003FFF00)`.
  3. Run `cons32_console_init`.
  4. Initialise the pool, build the shims from the export table, write the info block, and print `CONS-32 kernel 1` on the first line.
  5. Call `KernelMain()`, which later tasks extend.
- **Export table:** the static array `KExport kernel_exports[] = { {"Name", &Function}, ... }`.
  - It lists the core API of kernel-v1.md plus `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strchr`, `Print`, `cons32_print`, `cons32_vprint`, `cons32_putc`, `cons32_puts`, `cons32_set_attr`, `abs`, `malloc`, `free`, `realloc`, `calloc`, `exit` and `abort`.
  - Until Task 4, `malloc` and the other allocation calls map to the system heap, and `exit` and `abort` to a kernel panic.
  - Task 4 re-points those exports by changing their shim targets, which also proves the shim mechanism.
- **Functions:**
  - `U32 SymLookup(U8 *name)` returns the shim address, or 0.
  - `U8 *SymName(U32 address, U32 *offset)` returns the name for an address.
  - `I32 SymExport(U8 *name, U32 target)`.
  - `U0 SymWithdraw(U8 *name)`.
  - `U32 PagesAlloc(U32 n)` takes the lowest run of free pages, or returns 0.
  - `U0 PagesFree(U32 base, U32 n)`.
  - `U0 Panic(U8 *message)` prints `PANIC: message` and halts with TOS `0x50414E43`.
- **kernel-v1.md** pins:
  - the memory map, the info block, the crash record, the task table and the symbol table, with the layouts from Global Constraints;
  - the error codes;
  - the core API names and signatures for all tasks. They are listed in Tasks 4–6, and any of them may be implemented later than this task.

- [ ] **Step 1: Write failing tests.** `kernel.sh` boots `build/kernel.c32n` in `cons32-mcp` with `run_until` 5,000,000 clocks. Then:
  - `console_read` line 0 is `CONS-32 kernel 1`.
  - `memory_read` at `003FFF00` shows the magic and version 1.
  - The symbol count equals the export table length.
  - The first symbol entry's shim word decodes as `JMP` to its target.
  - The test kernel halts with `600D`, and its tests cover `PagesAlloc` (lowest run, exhaustion returns 0, free then realloc) and `SymExport` (a duplicate is rejected with -2, and a withdrawn name is not found).
- [ ] **Step 2: Run** `make test-kernel`, a new target that `make test` includes. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `kernel: boot, memory, info block, exports and shims`.

### Task 4: Tasks, scheduling and trap handling

**Files:**
- Create: `kernel/task.c` (control blocks, spawn and exit), `kernel/sched.c` (ready queues, timer handler, yield and sleep), `kernel/trap.c` (the trap handler and crash record), `kernel/heap.c` (task heaps), `kernel/test/task_test.c`
- Modify: `kernel/exports.c`, `spec/abi/kernel-v1.md`

**Interfaces:**
- **Core API:**
  - `I32 TaskSpawnFn(U0 (*fn)(), U8 *name, I32 priority, U32 heap_pages)` returns the id, -3 or -7.
  - `U0 TaskExit(I32 code)` and `I32 TaskKill(I32 id)`.
  - `U0 TaskYield()`, `U0 TaskSleep(U32 ms)` and `I32 TaskWait(I32 id)`, which blocks and returns the exit code.
  - `I32 TaskId()` and `U32 TimeMs()`.
  - `exit` is `TaskExit`. `abort` kills the caller with exit code -1.
  - `malloc`, `free`, `realloc` and `calloc` use the calling task's heap. Make the runtime allocator work on an explicit heap instance, keeping `cons32_heap_init` for the system heap, rather than copying it.
- **Defaults:** 16 heap pages (64 KiB) when `heap_pages` is 0.
- **Preemption:**
  - The timer 0 handler is an `interrupt` function. It acknowledges the timer and IRQ source 0, counts the tick, wakes sleepers and, when the running task's slice is over, calls `Schedule()`, which uses `SwitchContext`.
  - `TaskYield` runs `Schedule()` with interrupts off (DI), and the resumed task restores its own IE.
  - The idle task (id 0) loops on `TaskYield`.
- **Traps:**
  - At boot the kernel fills the trap stack fields of a 76-byte frame, using a trap stack in kernel BSS: 1 KiB of data stack and 4 KiB of return stack.
  - It then calls `SetTrapHandler(frame, KernelTrap)`.
  - **`KernelTrap`:**
    1. Copy frame words 4–48 into the crash record.
    2. Walk at most 13 frames of the trapped task's return stack within its slot bounds.
    3. Bump the sequence.
    4. Print `TRAP task <id> <name>: reason <n> at <pc hex>`.
    5. Clear frame STATUS.
    6. Kill the task.
    7. Run `SwitchContext(0, next)`.
  - A trap in task 0 is a panic.
- **Task table:** kept live, as kernel-v1.md defines it.

- [ ] **Step 1: Write failing tests** in `kernel/test/task_test.c`, run by `kernel.sh` on the test kernel:
  - Three background tasks that busy-loop make progress under preemption, each counter at least 10 after 2 s of machine time.
  - Priority: a system-priority task that loops for 50 ms finishes before a background one starts its next slice.
  - `TaskSleep(100)` wakes no earlier than 100 ms of ticks.
  - `TaskWait` returns the exit code.
  - Per-task heap: 64 tasks spawned and exited in sequence leave the pool exactly as it was. The 65th concurrent spawn fails with -7, and an oversized heap fails with -3 (Review Focus 4).
  - A task that divides by zero produces a crash record with reason 9, and the other tasks keep running.
  - A task that traps inside `cons32_puts` while the kernel holds interrupts off does not stop the console from working for the next task (Review Focus 1).
  - `TaskYield` and `TaskSleep` called in a tight loop by 10 tasks under a 1-tick timer never corrupt a context. Each task checks a canary on its own data stack (Review Focus 2).
- [ ] **Step 2: Run** `make test-kernel`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `kernel: tasks, preemptive scheduling and trap handling`.

### Task 5: Disk driver and the file system

**Files:**
- Create: `kernel/disk.c` (sector read and write by polling, with interrupts held off per sector), `kernel/fat.c`, `kernel/dir.c`, `kernel/path.c`, `kernel/file.c` (the API), `kernel/test/fat_test.c`
- Modify: `kernel/exports.c`, `kernel/boot.c` (mount at boot, with `KERR_CORRUPT` reported but not fatal), `spec/abi/kernel-v1.md`

**Interfaces:**
- **Core API:**
  - `I32 FileRead(U8 *path, U8 *buf, U32 max)` returns the size.
  - `I32 FileWrite(U8 *path, U8 *buf, U32 size)`, `I32 FileAppend(...)` and `I32 FileDelete(U8 *path)`.
  - `I32 FileSize(U8 *path)` and `I32 DirMake(U8 *path)`.
  - `I32 DirList(U8 *path, U8 *buf, U32 max)` writes `NAME.EXT` or `NAME/` lines separated by `\n` and returns the count.
- **Paths:**
  - `/`-rooted, or relative to the calling task's current directory, which `I32 DirChange(U8 *path)` and `U8 *DirCurrent()` manage.
  - The behaviour follows fat-v1.md exactly: allocation order, order of effects, the lexical `..` and the corruption rules.
- **Disk driver:** before each command it acknowledges any stale status from an earlier transfer (Review Focus 1).

- [ ] **Step 1: Write failing tests.**
  - `fat_test.c` on the test kernel, booted with a formatted `--disk`, performs a fixed sequence: mkdir, write, append across clusters, write over, delete, nested directories, a full disk.
  - `kernel.sh` saves the medium with the monitor's `--disk-out` and compares it with `cons32-disk` running the same sequence on a fresh image. They must be byte-identical.
  - A corrupted chain makes `FileRead` return -8.
- [ ] **Step 2: Run** `make test-kernel`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `kernel: disk driver and FAT file system`.

### Task 6: The ELF loader and running programs

**Files:**
- Create: `kernel/elf.c` (parse and check against elf-v1.md), `kernel/load.c` (place, relocate, export, start), `kernel/codearea.c` (first-fit blocks in the code area after the shim block), `tests/kernel/programs/*.c` and `*.HC`
- Modify: `kernel/exports.c`, `Makefile` (`build/system.img`), `spec/abi/kernel-v1.md`

**Interfaces:**
- **Core API:** `I32 TaskRun(U8 *path, I32 priority)`. It loads a program object from the disk and returns the task id, or -1, -3, -4, -7, -8, -9 or -10.
- **Loading:**
  - `.text`, `.data` and `.bss` go into one code-area block. BSS is zeroed.
  - Undefined symbols resolve through `SymLookup`, and the rest by section base plus value.
  - Each `R_CONS32_32` is applied as S + A.
  - Global `STT_FUNC` symbols other than `__cc_entry` and `main` get shims and are exported. A name already exported fails the load with -2.
  - The task runs `__cc_entry` and then `TaskExit(result)`.
- **Exit:** the task's symbols are withdrawn (their shims re-pointed to `WithdrawnSymbol`, which kills its caller with exit code -10). Its code-area block, pages and slot are freed. Shims are never freed.
- **`build/system.img`:** `cons32-disk` formats it, then creates `/BIN` holding every `tests/kernel/programs/*` compiled with `cons32cc -c` (named by stem, 8.3) and `/README.TXT`.

- [ ] **Step 1: Write failing tests.** `kernel.sh`, using the test kernel and `system.img`:
  - `HELLO` prints and exits 0.
  - `ARGS` exercises `malloc` and the string functions.
  - `EXPORT` exports `Twice` and sleeps 500 ms before exiting, so a `USE` run during that time calls `Twice` through the symbol table. A `USE` run after `EXPORT` exits is killed with -10.
  - `MISSING` imports an undefined name and fails with -10 and the name, leaving the pool and code area as before (Review Focus 3).
  - `BADPTR` loads from `01000000` and leaves a crash record with reason 12 and the right fault address.
  - Loading a library object fails with -9.
  - Filling the code area fails with -3 and leaves no task behind (Review Focus 4).
- [ ] **Step 2: Run** `make test-kernel`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `kernel: ELF loader and programs from disk`.

### Task 7: The shell, a HolyC32 program

**Files:**
- Create, in the kernel (C): `kernel/input.c`, which routes character events to the foreground task and provides `I32 GetChar()` and `Bool KeyAvail()`.
- Create, the shell (HolyC32): `system/shell/shell.HC` (read line, dispatch), `system/shell/files.HC`, `system/shell/tasks.HC`, `system/shell/monitor.HC`.
- Modify:
  - `kernel/main.c`: `KernelMain` runs `/BIN/SHELL` as "SHELL" at interactive priority, restarts it when it exits, and prints `error: no /BIN/SHELL` and idles if the file is missing.
  - `kernel/exports.c`, `kernel/include/kernel.h` and `spec/abi/kernel-v1.md`.
  - `Makefile`: `system.img` gains `/BIN/SHELL`, built with `cons32cc -c`.
  - README.

**Interfaces:**
- **New core API for the shell:**
  - `I32 TaskInfo(I32 id, KTaskInfo *out)`, where `KTaskInfo` copies one task table entry.
  - `I32 TaskForeground(I32 id)`, which routes input to that task. The shell sets it for a waited program and takes it back after.
  - `SymLookup` and `SymName`, exported.
- **Rule:** the shell uses only exported kernel calls. `peek` and `poke` read RAM directly, in the shared address space, after a range check.
- **Prompt:** `<cwd>> `, for example `/> `.
- **Commands** (case-insensitive):

  | Command | Action |
  | --- | --- |
  | `help` | List the commands |
  | `ls [path]` | List a directory |
  | `cd path` | Change directory |
  | `cat path` | Show a file |
  | `mkdir path` | Make a directory |
  | `rm path` | Remove a file or empty directory |
  | `run path [&]` | Run a program. `&` runs it in the background; otherwise the shell waits and then prints `exit <code>`. A bare name is looked up in `/BIN` |
  | `ps` | One line per task: id, state, priority, name, pages |
  | `kill id` | Kill a task |
  | `peek addr [count]` | Hex words, RAM only |
  | `poke addr value` | Write a word, RAM only |
  | `sym name` or `sym addr` | Look up a symbol in either direction, as `name+offset` |

- **Errors** print as `error: <message>` in the compiler's friendly style.
- **Input:**
  - Keyboard input goes to the foreground task: the shell, or the program it waits on.
  - Backspace edits the line, and Enter submits it.
  - Input from a full FIFO is dropped without blocking (Review Focus 5).

- [ ] **Step 1: Write failing tests.** In `kernel.sh` on the real kernel with `system.img`, drive everything with `console_type` and `console_read`:
  - Each command's happy path and one error path.
  - `run HELLO` shows its output and then `exit 0`.
  - Text typed while `ECHO` runs reaches `ECHO`, and after it exits the shell prompt answers again (Review Focus 5).
  - `run SPIN &` followed by `ps` shows SPIN in the background.
  - `kill` removes it.
- [ ] **Step 2: Run** `make test-kernel`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `kernel: console shell`.

### Task 8: Kernel-aware MCP tools and the end-to-end test

**Files:**
- Create: `simulator/machine/kernel_view.odin` (decode the info block, crash record, task table and symbol table), `simulator/machine/kernel_view_test.odin`, `mcp/kernel.odin`
- Modify: `mcp/tools.odin` (tool count), `tests/integration/kernel.sh`, README, `docs/adr/0011-phase5c-kernel.md` (status: kernel implemented)

**Interfaces:**
- **`crash_report`:**
  - If the info block magic is valid and the crash sequence is nonzero, it returns the record decoded, with every backtrace address resolved to `name+offset`.
  - If the CPU is Halted or Faulted, it also returns the CPU fault. If the trap frame STATUS is 1, it adds "delivery in progress", which is how the R6 spill re-fault shows.
  - With no kernel present (bad magic), it reports only the CPU state.
- **`task_list`:** the live tasks from the task table.
- **`symbol_lookup`:** takes `{name}` or `{address}` and returns the shim, the target and `name+offset`.
- **Rules:**
  - All three read RAM through the `read_memory` procedures from Plan C1 Task 3, and read only the documented records.
  - They return a tool error when the magic or version is wrong.
  - Replies obey the oversize guard.

- [ ] **Step 1: Write failing tests.**
  - `kernel_view_test.odin` decodes hand-built records, including a bad magic and a truncated symbol table.
  - The end-to-end `kernel.sh` on the real kernel and `system.img`:
    1. Boot and `ls /BIN`.
    2. `run HELLO`.
    3. `run BADPTR`, then `crash_report` shows reason 12, the fault address and a backtrace whose top entry resolves inside `BADPTR`'s code by `symbol_lookup`.
    4. The shell prompt still answers.
    5. `task_list` matches `ps`.
    6. `memory_write` patches a word of `PATCHME`'s data while it waits for a key, the key is typed, and its output shows the patched value.
- [ ] **Step 2: Run** `make test`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test` and `make test-desktop`. Expected: PASS.
- [ ] **Step 5: Commit** `mcp: crash_report, task_list and symbol_lookup`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
