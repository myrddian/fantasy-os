<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Utilities Plan U1: Platform for the Utilities — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Everything the utilities need underneath them:
- the kernel additions;
- FAT v2, with 40-character names and change stamps;
- the compiler's per-file default, with `--compile-all`;
- `main(argc, argv)` for programs;
- a configurable session at boot;
- a shell that passes arguments.

**Architecture:** Every change here is additive to the kernel interface v1. FAT v2 is the one format break. `cons32-disk` gains an upgrade command, and the kernel and the tool keep their byte-for-byte cross-check.

**Tech Stack:** C (kernel, compiler), HolyC32 (shell), Odin (`cons32-disk`), POSIX sh tests through MCP and the monitor.

**Spec:** [ADR 0015](../../adr/0015-system-utilities.md). Also read `spec/abi/kernel-v1.md`, `spec/disk/fat-v1.md`, `spec/abi/elf-v1.md` and `spec/lang/c-builtins-v1.md`.

## Global Constraints

- Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0015 before each task. `LC_ALL=C make test` and `make test-desktop` must pass at every commit.
- Write the kernel in C and the shell in HolyC32. The compiler stays in its subset and must keep passing `make compiler-selfcheck`.
- In the C API, strings are `const char *` and byte buffers are `uint8_t *`, following the convention in kernel-v1.
- New kernel calls are added to `kernel/exports.c`, one per line, to `kernel/include/kernel.h` and to kernel-v1.md. The existing core calls keep their signatures.
- **FAT v2, exact values:**
  - Boot block magic `43 33 32 46`, version 2. The disk change counter is the u32 at byte 32.
  - A directory entry is 64 bytes:

    | Bytes | Field |
    | --- | --- |
    | 0–39 | Name, ASCII, NUL-padded, compared case-insensitively, stored as written. Bytes 20–7E except `/` |
    | 40 | Attributes, bit 0 = directory |
    | 41–43 | Reserved, 0 |
    | 44–47 | Stamp |
    | 48–51 | First cluster |
    | 52–55 | Size |
    | 56–63 | Reserved, 0 |

  - First name byte `00` means end, `E5` means deleted.
  - Eight entries per sector. The root is still sectors 65–96, giving 256 entries. Everything else (layout, table and allocation order) is as in v1.
- **Stamps.** Each create, write, append, rename and mkdir does this, in order:
  1. Increments the counter.
  2. Writes the boot-block word.
  3. Stores the new value in the entry it changes, together with the operation's other entry updates.

  `rm` writes no stamp.
- **Compiler CLI:**
  - `cons32cc FILE` writes one ELF object, `FILE`'s stem plus `.o`, unless `-o` says otherwise.
  - `--compile-all FILES…` is today's whole-program mode.
  - More than one input without `--compile-all` is an error.
  - `-c` is accepted and does nothing.
  - `-S` and `-E` keep working for one file.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **The two FAT implementations stay identical:**
   - The kernel and `cons32-disk` produce byte-identical v2 images for the same operations, stamps included.
   - A failed operation (disk full, a bad name) leaves the counter unchanged.
2. **Names at the 40-byte boundary.** A name of exactly 40 bytes is accepted, and 41 is rejected. Mixed-case lookup finds the same entry. A lowercase `#include "codegen.h"` resolves on the disk.
3. **`TaskRunWith` arguments:**
   - An empty string, many spaces and a very long string all work.
   - When the arguments don't fit, the call fails cleanly with -3 and leaves no task behind.
   - `argv[argc]` is NULL.
4. **Boot without `/SYS/BOOT.CFG`,** or with a session that is missing or crashing, falls back to SHELL, with the existing backoff.
5. **Host builds after the CLI change.** Every Makefile target that compiled several files at once now uses `--compile-all`. `make clean && make test` passes with nothing left silently compiling only the first file.

---

### Task 1: FAT v2 in the spec and in `cons32-disk`

**Files:** `spec/disk/fat-v2.md` (new; fat-v1 gets a superseded-by line), `toolchain/disk/*.odin`, tests, `Makefile`, and README.

**Interfaces:**
- **`cons32-disk`:** every command works on v2. A new `IMAGE upgrade` rewrites a v1 image as v2. Names and data are kept, and each entry gets a stamp in the image's directory walk order.
- **`ls -l`:** prints the stamp.
- **`build/system.img`** is v2.

- [ ] **Step 1: Write failing tests.**
  - Format, mkdir, put, write and append stamp in order, and the counter matches.
  - A 40-byte name is accepted and a 41-byte name rejected.
  - Lookup is case-insensitive.
  - A full disk, a bad name and a missing directory each leave the image, counter included, byte-identical.
  - `upgrade` of a v1 image preserves the content.
  - A v1 image given to a v2 command fails with a message that names `upgrade`.
- [ ] **Step 2: Run** `make test-disk`. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test-disk`. Expect PASS. Kernel tests may fail until Task 2; mark that in the commit message only if so.
- [ ] **Step 5: Commit** `disk: FAT v2 with 40-character names and change stamps`.

### Task 2: FAT v2 in the kernel, plus `FileStat` and `FileRename`

**Files:** `kernel/fat*.c`, `kernel/dir*.c`, `kernel/path.c`, `kernel/file*.c`, `kernel/test/*`, `tests/integration/kernel/fat.sh`, `spec/abi/kernel-v1.md`, `kernel/include/kernel.h` and `kernel/exports.c`.

**Interfaces:**
- **`I32 FileStat(const char *path, KFileStat *out)`.** `KFileStat` is `{ uint32_t size, stamp; uint8_t is_dir; }`.
- **`I32 FileRename(const char *from, const char *to)`.** It moves an entry within the disk. The source and destination may be in different directories.
  - The new entry is added first, and the old one is then marked `E5`. The new entry carries a fresh stamp.
  - It fails with -2 if the destination exists. It fails with -4 when renaming a directory into itself.
  - The v2 spec gets a rename operation with this order of effects, and `cons32-disk rename` is added.

- [ ] **Step 1: Write failing tests.**
  - The kernel cross-check sequence adds a long name, a mixed-case lookup, `FileRename` across directories and `FileStat` stamps. The image is byte-identical to the `cons32-disk` replay, at the checkpoint and after the fill.
  - `FileRename` error cases.
- [ ] **Step 2: Run** `make test-kernel`. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: FAT v2, FileStat and FileRename`.

### Task 3: Arguments, bigger heaps and `main(argc, argv)`

**Files:** `kernel/load.c`, `kernel/task.c`, `kernel/include/kernel.h`, `kernel/exports.c`, `compiler/codegen_start.c` (the `__cc_entry` call), `spec/abi/elf-v1.md` (entry rules), `spec/abi/kernel-v1.md`, `tests/kernel/programs/argv.c`, and kernel tests.

**Interfaces:**
- **`I32 TaskRunWith(const char *path, const char *args, I32 priority, U32 heap_pages)`.**
  - 0 pages means 16. `args` may be NULL.
  - The kernel copies `path` and `args` into the new task's heap and splits them at runs of spaces. `argv[0]` is the path. No quoting.
- **`char **TaskArgv(int32_t *argc)`.**
- `TaskRun(path, priority)` becomes `TaskRunWith(path, NULL, priority, 0)`.
- **`__cc_entry`** calls `main(argc, argv)` when `main` takes two parameters. It gets them from the kernel export `TaskArgv`, resolved like any other import. A `main(void)` is called as before.
  - Record this in elf-v1. It means a program object that uses `main(argc, argv)` imports `TaskArgv`.

- [ ] **Step 1: Write failing tests.**
  - ARGV prints its argc and argv. Run it with no arguments, with `"a  b   c"`, and with 3,000 characters of arguments.
  - A heap of 600 pages works.
  - An oversized heap returns -3 and leaves no task behind.
  - A `main(void)` program still runs.
- [ ] **Step 2: Run** `make test-kernel`. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test`. Expect PASS, including `compiler-selfcheck`.
- [ ] **Step 5: Commit** `kernel: program arguments and heap sizes; main(argc, argv)`.

### Task 4: The compiler's per-file default and `--compile-all`

**Files:** `compiler/options.c`, `compiler/main.c`, `Makefile` (every multi-file `cons32cc` call), `tests/compiler/*.sh`, `spec/abi/elf-v1.md` (if it mentions `-c`), and README.

**Interfaces:** as listed under Compiler CLI in the Global Constraints.

- [ ] **Step 1: Write failing tests.**
  - `cons32cc x.c` writes `x.o`, a valid ELF object.
  - Two inputs without `--compile-all` give an error that names the flag.
  - `--compile-all a.c b.c` writes the same image as today's call did.
  - `-c` is still accepted.
- [ ] **Step 2: Run** `make test-compiler`. Expect FAIL.
- [ ] **Step 3: Implement.** Update every Makefile and script use. `grep -rn 'cons32cc' Makefile tests scripts` must show no multi-file call without `--compile-all`.
- [ ] **Step 4: Run** `make clean && make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 5: Commit** `compiler: one object per file by default; --compile-all`.

### Task 5: Full input, console control, memory queries and the session

**Files:** `kernel/input.c`, a new `kernel/console_api.c`, `kernel/memory.c` and `kernel/task.c` (queries), `kernel/shell.c` (session boot), `kernel/include/kernel.h`, `kernel/exports.c`, `spec/abi/kernel-v1.md`, `system/shell/*.HC` (run with arguments), `Makefile` (`/SYS/BOOT.CFG` on the image), and tests.

**Interfaces:**
- **`I32 GetEvent()`.** It blocks, returns the next FIFO word for the foreground task, and covers keys and characters. `GetChar` keeps skipping key events. Both draw from one queue, and each call takes what it wants.
- **Console calls:** `U0 ConGoto(I32 x, I32 y)`, `U0 ConClear()`, `U0 ConPutAt(I32 x, I32 y, U8 ch, U8 attr)` and `U0 ConSize(I32 *w, I32 *h)`, holding the console lock.
- **Memory queries.** `I32 MemInfo(KMemInfo *out)` returns pool pages total and used, code area bytes total and used, and system heap bytes total and used. `I32 TaskMem(I32 id, KTaskMem *out)` returns heap base and pages, code block base and size, and the stack slot bases.
- **`const char *SessionPath()`.**
  - At boot, KernelMain reads `/SYS/BOOT.CFG`. It is a text file whose `SESSION=PATH` line names the session, and it runs that instead of SHELL.
  - It falls back to `/BIN/SHELL` when the file or the session is missing, or after 5 quick failures. Each fallback prints one line.
  - The image ships with `SESSION=/BIN/SHELL`.
- **Shell.** `run PROGRAM [args…] [&]` passes the arguments through `TaskRunWith`, and bare names follow the existing lookup.

- [ ] **Step 1: Write failing tests.**
  - `GetEvent` delivers a key press and a character in order.
  - The console calls place text exactly where asked (`console_read`).
  - `MemInfo` and `TaskMem` agree with the task table and pool.
  - `BOOT.CFG` naming HELLO runs HELLO and then falls back to SHELL with a message.
  - A missing `BOOT.CFG` boots SHELL.
  - `run ARGV x y` prints `argc 3`.
- [ ] **Step 2: Run** `make test-kernel`. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `make test` and `make test-desktop`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: events, console control, memory queries and session boot`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
