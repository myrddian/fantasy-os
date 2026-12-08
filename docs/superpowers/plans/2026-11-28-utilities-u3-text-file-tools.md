<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Utilities Plan U3: Text and File Tools — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build ADR 0015's first utility group as programs in `/BIN`:
- the file tools `ls -l`, `cp`, `mv`, `rm`, `mkdir`;
- the text tools `hexdump` and `grep`;
- the pager `more`;
- `help`, with pages in `/SYS/HELP`;
- a read-only `fsck`.

**Architecture:**
- **One program per tool.** Each tool is a HolyC32 program, compiled by `cons32cc` and linked by `ld` with the C library, like the shell's own programs.
- **Shared helpers.** Argument checks, error lines, directory listing with retry, and whole-file reading live in one header-style source, `system/tools/tool.HC`, which each tool `#include`s. Every helper is `static`.
- **One kernel addition.** `fsck` needs the disk itself, so the kernel gains a read-only `DiskRead`, serialised with the file calls.

**Tech Stack:** HolyC32 (tools), C (kernel), the Makefile, POSIX sh tests through MCP.

**Spec:** [ADR 0015](../../adr/0015-system-utilities.md), "Utilities, in build order", item 1. Also read `spec/abi/kernel-v2.md` (and v1 for the file calls), `spec/disk/fat-v2.md` and `system/shell/*.HC` (the style and the error wording).

## Global Constraints

- **Process:**
  - Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0015 before each task.
  - `LC_ALL=C make test` before every commit, and `make test-all` once at the end.
  - Never run `make test-selfhost`.
  - Every `make test` target stays under 60 seconds. Slow sessions go to `make test-slow`.
- **Programs:**
  - **Location.** Sources are `system/tools/NAME.HC`, built to `build/programs/NAME` and installed as `/BIN/NAME` on `build/system.img`. Names are uppercase on the disk: `LS`, `CP`, `MV`, `RM`, `MKDIR`, `HEXDUMP`, `GREP`, `MORE`, `HELP`, `FSCK`.
  - **Invocation.** They run as `run NAME args` from SHELL, or from any session with `TaskRunWith`.
  - **Exit status.** A tool exits 0 on success and 1 on any error. A usage error also exits 1.
  - **Error lines,** as SHELL words them:
    - `error: cannot VERB 'PATH': TEXT` for a failed call, with SHELL's error texts;
    - `usage: NAME ARGS` for wrong arguments.
  - Options come before operands. An unknown option is a usage error. `--` ends options.
- **The shell:**
  - The built-ins stay as they are.
  - The built-in `help` list gains one last line: `run HELP NAME for a program's help`.
  - `shell.sh`'s count of `/BIN` entries is updated.
- **Tool behaviour:**

  | Tool | Behaviour |
  | --- | --- |
  | `ls [-l] [PATH…]` | Without `-l`, the names, one per line, `/` after a directory, as SHELL's `ls`. With `-l`, one line per entry: kind (`d` or `-`), size in decimal right-aligned in 10 columns, stamp in decimal right-aligned in 10 columns, then the name. The stamp is the FAT v2 change stamp. A PATH that names a file lists that file alone |
  | `cp SRC DST` | Copies a file. When DST is an existing directory, the copy is DST/basename(SRC). It refuses a directory SRC with `error: cannot copy 'SRC': is a directory`. It reads the whole source then writes once; it never truncates DST before the source is read |
  | `mv SRC DST` | `FileRename`. When DST is an existing directory, the result is DST/basename(SRC) |
  | `rm [-r] PATH…` | `FileDelete`. A non-empty directory without `-r` gives `error: cannot remove 'PATH': directory not empty`. With `-r`, contents first, depth first. It continues past a failed operand and exits 1 at the end if any failed |
  | `mkdir [-p] PATH…` | `DirMake`. With `-p`, missing parents are made, and an existing directory is not an error |
  | `hexdump [-s OFFSET] [-n COUNT] FILE` | 16 bytes per line: 8-digit hex offset, two spaces, 16 two-digit hex bytes separated by spaces with an extra space after the eighth, two spaces, then `\|` ASCII `\|` with bytes outside 20–7E as `.`. A last short line is padded so the ASCII column lines up. OFFSET and COUNT are decimal or `0x` hex |
  | `grep [-i] [-n] [-v] PATTERN FILE…` | Literal substring search (*ruling*: no regular expressions in U3). `-i` ignores ASCII case, `-n` prefixes `N:` line numbers, `-v` selects non-matching lines. With more than one FILE, each line is prefixed `FILE:`. Exit 0 if any line was selected, 1 if none, 2 on an error |
  | `more FILE` | Full-screen pager on the 80 × 30 console. Line 30 is a status line, `FILE  LINE/TOTAL` with `(END)` at the end. Keys: space next page, `b` previous page, Return next line, `/` then text and Return searches forward from the line after the top for a literal match and puts it at the top, `n` repeats the search, `q` quits. Long lines wrap. It clears the screen on exit |
  | `help [NAME]` | Prints `/SYS/HELP/NAME.TXT` (NAME uppercased). With no NAME, prints `/SYS/HELP/INDEX.TXT`. A missing page gives `error: no help for 'NAME'` |
  | `fsck` | Read-only check of the mounted disk (*ruling*: no repair in U3). It prints one line per problem, then `fsck: N problems` and exits 0 when N is 0, 1 otherwise. Checks are listed in Task 5 |

- **`/SYS/HELP`:** one page per tool, as `NAME.TXT` with the usage line first, plus `INDEX.TXT` listing every page. Pages wrap at 78 columns.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **Paths with long names and mixed case.** FAT v2 allows 40-byte names, compared case-insensitively. `cp`, `mv` and `rm -r` work on such names, and `cp x X` is refused as the same file.
2. **Copying onto itself, and into a directory.** `cp A A` and `mv A A` fail without losing A. `cp A DIR` writes `DIR/A`.
3. **Files larger than the first heap arena.** A 2 MiB file survives `cp`, and `hexdump -s` and `grep` work on it. The C library's heap grows to hold it.
4. **The pager at the edges:**
   - an empty file;
   - a file shorter than one screen;
   - `b` on the first page;
   - a search with no match, which leaves the view and shows `not found` on the status line.
5. **A damaged disk.** `fsck` on a disk with a crafted bad chain, a cross-link and a lost cluster reports each problem once and exits 1. A clean disk reports 0 problems.

---

### Task 1: The shared helpers and the file tools

**Files:**
- `system/tools/tool.HC`, plus `ls.HC`, `cp.HC`, `mv.HC`, `rm.HC` and `mkdir.HC`.
- The Makefile, for the programs and the `/BIN` installs.
- `system/shell/shell.HC`, for the help hint.
- `tests/integration/kernel/tools.sh` (new), run by a new `test-tools` target in `make test`.
- `tests/integration/kernel/shell.sh`, for the `/BIN` count.
- README and `system/README.TXT`.

**Interfaces:**
- **Produces, for the tools of later tasks,** these static helpers in `tool.HC`:

  | Helper | Purpose |
  | --- | --- |
  | `ToolFail(verb, path, code)` | The `error: cannot VERB 'PATH': TEXT` line |
  | `ToolUsage(text)` | The `usage:` line |
  | `ToolList(path, &buf)` | Directory listing with retry on -3; returns the count or an error |
  | `ToolReadAll(path, &buf, &size)` | The whole file |
  | `ToolIsDir(path)` | Whether PATH is a directory |
  | `ToolJoin(dir, name, out, cap)` | Path joining |

- [ ] **Step 1: Write failing tests** in `tools.sh`, an MCP shell session on a scratch copy of the system image:
  - `run LS -l /BIN` shows `-` lines for the tools and `d` for `TST`, sizes equal to `FileSize`, and stamps that rise in install order.
  - `run MKDIR -p /T/A/B` exits 0. `run MKDIR /T/A` exits 1.
  - `cp` cases:
    - `run CP /SYS/BOOT.CFG /T` makes `/T/BOOT.CFG` with equal bytes.
    - `cp` onto itself fails, and the file is intact.
    - `cp` of a directory is refused.
    - A 40-byte name copies.
  - `run MV /T/BOOT.CFG /T/A` moves the file into `A`.
  - `rm` cases:
    - `rm` of a non-empty directory fails.
    - `run RM -r /T` removes the tree.
    - `rm` of two paths, one missing, removes the other and exits 1.
  - Usage errors print `usage:` and exit 1.
- [ ] **Step 2: Run** `make test-tools`. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `tools: ls -l, cp, mv, rm, mkdir`.

### Task 2: `hexdump` and `grep`

**Files:** `system/tools/hexdump.HC`, `grep.HC`, the Makefile, `tools.sh` (or a second script if `test-tools` nears 60 s).

**Interfaces:**
- **Consumes:** Task 1's helpers.

- [ ] **Step 1: Write failing tests:**
  - `hexdump` of a 20-byte file gives exactly two lines, in the format from the Global Constraints, padded.
  - `-s 0x10 -n 4` dumps 4 bytes at offset 16.
  - `grep` cases:
    - `grep -n KERNEL` over a text file numbers its matches.
    - `-i` finds mixed case.
    - `-v` inverts.
    - Two files give `FILE:` prefixes.
    - No match exits 1; a missing file exits 2.
  - Review Focus 3: both tools on a 2 MiB file.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `tools: hexdump and grep`.

### Task 3: `more`

**Files:** `system/tools/more.HC`, the Makefile, and a test script, using `push` for key events where characters are not enough.

**Interfaces:**
- **Consumes:** Task 1's helpers, plus `GetEvent`, `ConGoto`, `ConClear`, `ConPutAt` and `ConSize`.

- [ ] **Step 1: Write failing tests** that read the console with `console_read`:
  - The first page shows file lines 1–29 and the status line `NAME  29/TOTAL`.
  - Space shows lines 30–58, and `b` goes back.
  - `/needle` and Return puts the first match at the top, and `n` finds the next.
  - A search with no match shows `not found` and keeps the view.
  - `q` clears the screen and returns to the shell prompt with `exit 0`.
  - An empty file shows `(END)`.
  - A 100-column line wraps.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `tools: more, the pager`.

### Task 4: `help` and `/SYS/HELP`

**Files:**
- `system/tools/help.HC`.
- `system/help/*.TXT`: one per tool, one for SHELL describing its built-ins, and `INDEX.TXT`.
- The Makefile: `mkdir /SYS/HELP` and the `put` loop, modelled on `/SYS/INCLUDE`.
- The tests.

**Interfaces:**
- **Consumes:** Task 1's helpers.

- [ ] **Step 1: Write failing tests:**
  - `run HELP` prints the index.
  - `run HELP grep` prints `GREP.TXT`, whose first line is `usage: grep [-i] [-n] [-v] PATTERN FILE…`.
  - `run HELP nope` prints `error: no help for 'nope'` and exits 1.
  - Every tool in `/BIN` has a page. The test lists `/BIN` and checks each name.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `tools: help and /SYS/HELP`.

### Task 5: `DiskRead` and `fsck`

**Files:**
- **Kernel:** `kernel/` (a new `DiskRead` in the file layer, under the file lock); `kernel/exports.c`, appended at the end of the order; `kernel/include/kernel.h`.
- **Spec:** `spec/abi/kernel-v2.md`.
- **The tool:** `system/tools/fsck.HC`.
- **Tests:** a test that builds damaged images with `cons32-disk` plus raw byte edits (`dd`/`printf` at computed offsets), in `test-slow` if it is over 60 s.

**Interfaces:**
- **Produces:**
  - **`I32 DiskRead(U32 sector, U8 *buf)`** copies one 512-byte sector of the mounted disk into buf.
    - It returns 0, or -4 for a sector at or past the disk's end or a buf outside RAM, or -8 when no disk is mounted.
    - It holds the file lock, so it never races a file call.
    - It is read-only. There is no `DiskWrite`.

- [ ] **Step 1: Write failing tests:**
  - `DiskRead(0, buf)` returns the boot block, `43 33 32 46` and version 2. A sector past the end gives -4.
  - On a clean system disk, `run FSCK` prints `fsck: 0 problems` and exits 0.
  - On crafted images, each problem below is reported once, naming the path where there is one:
    - a chain leaving 97–16,383, which reports `bad chain`;
    - a chain longer than the file's size needs, which reports `size mismatch`;
    - a cluster used by two files, which reports `cross-linked`;
    - a used cluster that no file reaches, which reports `lost cluster`;
    - a stamp above the disk counter, which reports `stamp ahead`;
    - two names equal under case folding in one directory, which reports `duplicate name`;
    - a name byte outside 20–7E, which reports `bad name`.

    `fsck` then exits 1.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.** `fsck` reads the boot block, the table and the directory tree through `DiskRead`, and marks the clusters reached from the root against the table. It keeps a bitmap of 16,384 bits.
- [ ] **Step 4: Run** `LC_ALL=C make test`, and once at the end of the plan `LC_ALL=C make test-all`. Expect PASS.
- [ ] **Step 5: Commit** `tools: DiskRead and a read-only fsck`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
