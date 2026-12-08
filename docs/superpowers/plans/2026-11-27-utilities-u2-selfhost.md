<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Utilities Plan U2: Linker, Compiler on CONS-32, make, Self-Hosting — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** CONS-32 rebuilds its own compiler from its own disk with `make`, `CC` and `LD`. The result is byte-for-byte identical to the host's per-file build of the same sources.

**Architecture:**
- **Shared tool sources.** `ld` and `make` are new tools written in the compiler's C subset behind `compiler/sys.h`, like the compiler itself. Each source builds twice: with the host C compiler into `build/cons32-ld` and `build/cons32-make`, and with `cons32cc`, per file, plus `cons32-ld` into `/BIN/LD` and `/BIN/MAKE` on the system disk.
- **CONS-32 sys layer.** `compiler/sys_cons32.c` implements `sys.h` with the kernel's file calls.
- **Heap requests.** A program object can ask for a heap size, so `CC` gets the megabytes it needs.

**Tech Stack:** C (compiler subset), the kernel API, the Makefile, POSIX sh tests, and the monitor for the long self-host run.

**Spec:** [ADR 0015](../../adr/0015-system-utilities.md), "The compiler and the build tools" and "The self-hosting proof". Plan U1 provides:
- `TaskRunWith` and `TaskArgv`;
- `main(argc, argv)`;
- `FileStat` stamps and `FileRename`;
- FAT v2 with long names;
- per-file `cons32cc`;
- `run` with arguments.

## Global Constraints

- Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0015 before each task. `LC_ALL=C make test` and `make test-desktop` pass at every commit.
- `ld` and `make` live in `tools/ld/` and `tools/make/`. They obey the compiler's subset rules and are checked like `compiler-selfcheck` (a self-build plus the forbidden-call scan). They reach the host only through `compiler/sys.h`. `sys.h` may grow; every new entry is implemented in `sys_host.c`, `sys_stub.c` and `sys_cons32.c`.
- **Deterministic output.** The same inputs give byte-identical output on host and machine. No timestamps, paths or memory addresses go into any output.
- **Heap requests (ruling):** a program object may define a global 32-bit data word `__cc_heap_pages`. `TaskRunWith` uses the larger of the caller's `heap_pages` and that value, a request above the pool fails with -3, as `TaskRunWith` does. kernel-v1.md and elf-v1.md record the rule. `CC` asks for 768 pages, `LD` for 128 and `MAKE` for 32.
  - *Note:* Ruling R3 raised `LD`'s request to 768 pages after measurement: linking CC's 73 objects in Task 4 needed 640 to 704 pages, as ld holds every input and the output in memory. With its merged buffers sized up front, the need is now 497 to 512 pages, and the request stays 768.
- **Linked symbols (ruling):** `ld` makes every symbol in its output local, except names listed with `--export NAME`. It never exports `__cc_entry` or `main`. A linked tool therefore exports nothing by default, which avoids name collisions between tools and the 23-byte export-name limit, with no kernel change.
- **On-disk layout:**

  | Path | Contents |
  | --- | --- |
  | `/BIN/CC`, `/BIN/LD`, `/BIN/MAKE` | The tools |
  | `/SYS/INCLUDE/` | The runtime headers from `compiler/runtime/include` plus `kernel/include/kernel.h` |

  `cons32cc` on CONS-32 searches `/SYS/INCLUDE` after the `-I` directories.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **Host and machine outputs are byte-identical,** for both `cc` and `ld`: one source gives one output.
2. **`ld` failures leave no output file.** This covers duplicate symbols, a missing `__cc_entry`, two entries, an unresolved internal reference and truncated inputs. Only kernel imports may stay undefined.
3. **`make` behaviour:**
   - It rebuilds exactly the out-of-date targets.
   - It stops at the first failing command and reports the target.
   - A missing dependency is an error.
   - A dependency cycle is an error, not a hang.
4. **The compiler on the machine** compiles a file with a long name (FAT v2), and resolves `#include` through `-I`, the current directory and `/SYS/INCLUDE`.
5. **A linked CC must load.** This was the export-name-length blocker the review found: `holyc_toplevel_statement` is 24 bytes, over the kernel's 23-byte export-name limit. Linked tools export nothing by default, so the test loads the linked `CC` and runs it.
6. **A failed self-host step fails the test loudly.** The test never silently passes on a partial build.

---

### Task 1: `ld`

**Files:**
- `tools/ld/*.c` and `tools/ld/*.h` (reading, merging, resolving, writing, main)
- `tests/ld/*.sh`
- `spec/abi/elf-v1.md` (the merged-object rules)
- `Makefile` (`build/cons32-ld`, `test-ld`, the self-build check)
- README

**Interfaces:**
- **Command line:** `ld [--export NAME]… -o OUT OBJ…`. Every symbol in the output is local except the names listed with `--export`; `__cc_entry` and `main` are never exported. It merges ELF v1 program and library objects into one program object, in the same nine-section layout.
- **Merging:**
  - Sections are concatenated in argument order. `.text` sections are word-aligned, and so are `.data` and `.bss`.
  - Local symbols keep their own object's scope.
  - Global definitions are resolved across objects. A duplicate global is an error naming both objects.
  - Relocations against resolved symbols are rewritten to section-relative form, so the output stays relocatable.
  - Undefined symbols remain only for names no object defines. They are kernel imports.
  - Exactly one `__cc_entry` must exist.
- **Failure:** any error writes nothing and exits 1.

- [ ] **Step 1: Write failing tests.**
  - Link the runtime-free test programs as two- and three-object programs. Load the result through the existing elflink test path and run it; the result must equal the `--compile-all` build.
  - Duplicate global; no entry; two entries.
  - A local symbol with the same name in two objects stays separate.
  - The output is byte-identical across two runs.
  - A linked program exports nothing by default, and `--export NAME` exports exactly that name.
- [ ] **Step 2: Run** `make test-ld`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `tools: ld, the object linker`.

### Task 2: The compiler and the linker on CONS-32

**Files:**
- `compiler/sys_cons32.c`
- `kernel/load.c` (heap requests)
- `compiler/options.c` (default `/SYS/INCLUDE` on CONS-32, selected by a define the CONS-32 build sets)
- `Makefile` (`build/programs/CC`, `LD` and the `system.img` additions)
- `spec/abi/kernel-v1.md`, `spec/abi/elf-v1.md`
- tests

**Interfaces:**
- **`sys_cons32.c`:**
  - `sys_read_file` uses `FileSize` and `FileRead`, into `malloc`.
  - `sys_write_file` uses `FileWrite`. The path `"-"` prints to the console.
  - `sys_diag` uses `Print`.
  - `sys_getenv` returns NULL.
  - `sys_exit` uses `exit`.
- **Building `/BIN/CC`:** every compiler source except `sys_host.c` and `sys_stub.c`, plus `sys_cons32.c`, compiled per file with `build/cons32cc`, then linked with `build/cons32-ld`. `/BIN/LD` is built the same way from `tools/ld`.

- [ ] **Step 1: Write failing tests.** An MCP shell session on the real kernel:
  1. `cd /SRC/T`, where the image ships `hello.c`, `util.HC` with a long name, and a header.
  2. `run CC hello.c`, then `run CC util.HC`.
  3. `run LD -o HELLO hello.o util.o`.
  4. `run HELLO` prints the expected text.

  Also check that the objects CC writes on the machine are byte-identical to `build/cons32cc` output for the same files: extract them with the monitor's `--disk-out`, or read them back through MCP and compare.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `system: CC and LD run on CONS-32`.

### Task 3: `make`

**Files:**
- `tools/make/*.c` and `tools/make/*.h` (parse, graph, stamps, run, main)
- `compiler/sys.h`: `sys_stamp(path, &stamp)` and `sys_run(argv)`, implemented in `sys_host.c` (mtime and `posix_spawn`), in `sys_cons32.c` (`FileStat` and `TaskRunWith` plus `TaskWait`) and in `sys_stub.c`
- `Makefile` (`build/cons32-make`, `test-make`, `/BIN/MAKE`)
- `spec/tools/make-v1.md` (new)
- tests

**Interfaces, pinned in `make-v1.md`:**
- **Command resolution:** a bare command name is resolved like the shell does, in `/BIN` and then `/DEMO`; a name with a `/` is a path.
- **Command line:** `make [-f FILE] [TARGET]`. The default file is `MAKEFILE` in the current directory, and the default target is the first rule.
- **Syntax:**
  - `NAME = value` defines a variable, expanded as `$(NAME)` everywhere after it.
  - `target…: dep…` starts a rule. Each following line that begins with a tab is a command.
  - `#` starts a comment.
  - There are no pattern rules and no shell: a command is a program path plus its arguments, run directly.
- **Out-of-date rule:** a target is rebuilt when it is missing, or when any dependency's stamp is newer than the target's. Dependencies are built first. A cycle is an error that names it.
- **Failure:** the first command that exits nonzero stops `make` with `make: TARGET: command failed (N)`. `make` then exits 1.

- [ ] **Step 1: Write failing tests.**
  - Host tests with `build/cons32-make` on temporary directories: rebuild only what changed, missing dependency, cycle, failing command, variables.
  - A machine test that runs a two-file `MAKEFILE` in `/SRC/T` through MCP.
- [ ] **Step 2: Run** `make test-make`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `tools: make`.

### Task 4: The self-hosting proof

**Files:**
- `Makefile` (`/SRC/CC` on a self-host image, `test-selfhost`)
- `tests/selfhost/MAKEFILE` (the on-disk build of `CC`)
- `kernel/test/selfhost_main.c` (a test-kernel `KernelMain` that runs `make` in `/SRC/CC` and then halts 600D or BAD)
- `tests/integration/selfhost.sh`
- README

**Interfaces:**
- **The image:** `build/selfhost.img` is `system.img` plus `/SRC/CC/` holding every compiler source and header, and the `MAKEFILE`.
- **The run:** the monitor runs the self-host test kernel with `--disk build/selfhost.img --disk-out build/selfhost-out.img` and a large `--max-clocks`.
- **The check:** `selfhost.sh` extracts `/SRC/CC/CC`, and every `.o`, with `cons32-disk get`. Each must be byte-identical to the host per-file build and to `cons32-ld`'s link.
- **Second step:** the test then boots `build/selfhost-out.img` with the machine-built compiler installed as `/BIN/CC`. It compiles and runs `/SRC/T/hello.c`.
- **Placement:** `make test-selfhost` is not part of `make test`. Its expected run time is recorded in the README.

- [ ] **Step 1: Write the test.** It fails, because the self-host kernel and image do not exist yet.
- [ ] **Step 2: Implement.**
- [ ] **Step 3: Run** `make test-selfhost`. Expected: PASS. Record the clock count and wall time.
- [ ] **Step 4: Run** `make test`. Expected: PASS.
- [ ] **Step 5: Commit** `selfhost: CONS-32 rebuilds its compiler`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
