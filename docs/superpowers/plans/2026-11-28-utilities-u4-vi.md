<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Utilities Plan U4: The Editor `vi` — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `/BIN/VI`, a small vim-style full-screen editor for CONS-32, as ADR 0015 lists it. It has normal, insert and command modes, the listed motions and edits, one level of undo, search, and `:w`, `:q`, `:wq` and `:q!`.

**Architecture:**
- **Program.** A HolyC32 program in `system/tools/vi/`, split by responsibility:

  | File | Holds |
  | --- | --- |
  | `buffer.HC` | Lines in memory; load and save |
  | `view.HC` | Drawing and scrolling |
  | `normal.HC` | Normal-mode keys |
  | `insert.HC` | Insert mode |
  | `ex.HC` | `:` commands |
  | `undo.HC` | One level of undo |
  | `vi.HC` | `main` and the key loop |

- **Shared code.** It reuses `system/tools/tool.HC`, `path.HC` and `match.HC`.
- **Input and screen.** It reads keys with `GetEvent` and draws with `ConGoto`, `ConClear`, `ConPutAt` and `ConSize`.

**Tech Stack:** HolyC32, the Makefile, POSIX sh tests through MCP.

**Spec:** [ADR 0015](../../adr/0015-system-utilities.md), "Utilities, in build order", item 2. U3's tools (`system/tools/`) and `more.HC` are the style and the console reference.

## Global Constraints

- **Process:**
  - Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0015 before each task.
  - `LC_ALL=C make test` before every commit, and `make test-all` once at the end.
  - Never run `make test-selfhost`.
  - Every `make test` target stays under 60 s.
- **Program:**
  - **Name and build.** Installed as `/BIN/VI`, run as `run VI [FILE]`, built like U3's tools. It needs a help page, `system/help/VI.TXT`, and a line in `INDEX.TXT`; `tools_help.sh` requires both.
  - **Exit status.** It exits 0 on `:q`, `:wq` and `:q!`, and 1 on a usage error.
- **Screen:**
  - The console is 80 × 30. Rows 0–28 show the file, and row 29 is the status line.
  - Long lines wrap onto the next screen rows. A line past the end of the file shows `~` in column 0.
  - A tab shows as spaces to the next multiple of 8 (*ruling*). Other bytes outside 20–7E show as `?`.
  - The status line shows:
    - in normal mode, `NAME [+] LINE,COL`, where `[+]` appears only when there are unsaved changes and LINE and COL count from 1;
    - in insert mode, `-- INSERT --` at the left;
    - in command mode, `:` and the text being typed;
    - after a command, its message, until the next key.
- **The buffer:**
  - **Load.** The whole file is read into memory as lines, split at `0A`.
  - **Save.** It writes lines joined by `0A`, with a final `0A` when the file had one or when it was empty and gained text (*ruling*). A `0D` before `0A` is kept as part of the line.
  - **A missing FILE** opens an empty buffer named FILE, and `:w` creates the file.
  - **No FILE** opens an empty unnamed buffer. `:w` then says `no file name` and saves nothing.
- **Keys:**
  - Characters arrive from `GetEvent` as `07xxxxxx` events. Escape is 1B, Return is 0D or 0A, and Backspace is 08 or 7F.
  - Key events, `01xxxxxx`, are ignored, except that the arrow keys move as `hjkl` do.
- **Normal mode:**

  | Keys | Action |
  | --- | --- |
  | `h`, `j`, `k`, `l` | Move one character or line. A line move keeps the column, clamped to the line's length |
  | `w` | Move to the start of the next word |
  | `b` | Move to the start of the previous word |
  | `0`, `$` | Move to the start or end of the line |
  | `x` | Delete the character under the cursor |
  | `dd` | Delete the line into the yank register |
  | `yy` | Copy the line into the yank register |
  | `p` | Put the register's lines below the current line |
  | `i`, `a`, `o` | Enter insert mode before the cursor, after it, or on a new line below |
  | `u` | Undo the last change, one level only. A second `u` redoes it (*ruling*: one level, as ADR 0015 says, with `u` toggling) |
  | `/TEXT` then Return | Search forward for the literal TEXT, wrapping at the end of the file. The cursor moves to the match, or the status says `not found` |
  | `n` | Repeat the last search |
  | `:` | Enter command mode |

  - **Words.** A word is a run of letters, digits and `_`, or a run of other non-blank characters.
  - **No counts** in U4 (*ruling*: `3dd` is not supported). An unknown key does nothing.
- **Insert mode:**
  - Printable characters and tab are inserted.
  - Return splits the line.
  - Backspace deletes the character before the cursor, and at column 0 joins the line to the previous one.
  - Escape returns to normal mode, moving the cursor one left as vi does.
- **Command mode:**
  - **Commands:**

    | Command | Action |
    | --- | --- |
    | `:w` | Writes the file and says `NAME: N lines written` |
    | `:w NAME` | Writes to NAME and renames the buffer |
    | `:q` | Quits, but refuses with `unsaved changes; :q! to discard` when there are unsaved changes |
    | `:q!` | Quits without saving |
    | `:wq` | Writes, then quits if the write succeeded |

  - **Errors.** An unknown command says `unknown command: TEXT`. A failed write shows the U3 error line and keeps the buffer.
  - **Editing the command.** Escape cancels it, and Backspace on an empty command cancels it.
- **On quit** the screen is cleared and the cursor goes home.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **Losing work.** `:q` with changes refuses. A failed `:w`, for example to a full disk or a bad path, keeps the buffer and the `[+]`.
2. **Line endings.** A file without a final newline, an empty file and a file with `0D 0A` lines each save back byte-identical when nothing was changed.
3. **Long lines and long files.** A 200-character line wraps, and the cursor tracks across the wrapped rows. A 2,000-line file scrolls with `j` past the bottom and with `k` past the top.
4. **Edge motions:**
   - `x`, `dd` and `p` on an empty buffer;
   - `b` at the start of the file and `w` at the end;
   - Backspace at line 1, column 0.

   None of these may crash or corrupt the buffer.
5. **Undo across mode changes.** `o`, typing, then Escape, then `u` removes the whole inserted line as one change.

---

### Task 1: Buffer, view, motions and `:` commands

**Files:**
- **Program:** `system/tools/vi/vi.HC`, `buffer.HC`, `view.HC`, `normal.HC` (motions only), `ex.HC`.
- **Build:** the Makefile (a multi-file program: one `--compile-all -c` object, as COPBLIT is built, or `#include`s, whichever matches the U3 tool rule best).
- **Help:** `system/help/VI.TXT` and `INDEX.TXT`.
- **Tests:** `tests/integration/kernel/tools_vi.sh` and a `test-tools-vi` target in `make test`; the `/BIN` count in `shell.sh`.

**Interfaces:**
- **Produces, for Tasks 2 and 3:**
  - **Buffer calls:** `BufInsertLine(at, text, len)`, `BufDeleteLine(at)`, `BufSetLine(at, text, len)`, `BufLine(at, &len)` and `BufCount()`.
  - **State:** the cursor `(line, col)` and a "changed" flag.
  - **Drawing:** `ViewDraw()` redraws the screen.

- [ ] **Step 1: Write failing tests.**
  - `run VI /S/A.TXT` on a 40-line file shows lines 1–29 and the status `A.TXT 1,1`.
  - `j` 30 times scrolls so that line 31 is visible.
  - `$` then `0` moves along the line, `w` and `b` move across words, and the status line follows.
  - `:q` exits 0 and clears the screen.
  - `:wq` on an unchanged file leaves it byte-identical (Review Focus 2's three files).
  - `:w` with no file name says `no file name`. An unknown command says `unknown command: x`.
  - A 200-character line wraps.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `vi: buffer, view, motions and : commands`.

### Task 2: Insert mode and the edits

**Files:** `system/tools/vi/insert.HC`, `normal.HC` (the edit keys), the tests.

**Interfaces:**
- **Consumes:** Task 1's buffer, cursor and view.
- **Produces:** the yank register, and a call `UndoRecord(...)` at each change point (a no-op until Task 3) so that Task 3 can hook in.

- [ ] **Step 1: Write failing tests:**
  - `i`, typing `hello`, then Escape inserts at the cursor. `a` inserts after it, and `o` opens a line.
  - Return splits a line, and Backspace at column 0 joins it to the previous one.
  - `x`, `dd`, `yy` and `p` act as the table says.
  - `[+]` appears after a change.
  - `:q` then refuses, `:q!` exits, and `:wq` writes the bytes the test expects.
  - Review Focus 4's edge cases leave a consistent buffer.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `vi: insert mode and the edits`.

### Task 3: Undo and search

**Files:** `system/tools/vi/undo.HC`, `normal.HC` (`u`, `/` and `n`), the tests, and `VI.TXT`.

**Interfaces:**
- **Consumes:** Task 2's `UndoRecord` points and Task 1's buffer.
- **Search:** it uses `system/tools/match.HC`'s literal matcher, as `grep` and `more` do.

- [ ] **Step 1: Write failing tests:**
  - `u` after `dd` restores the line, and a second `u` deletes it again.
  - `u` after `o`, typing and Escape removes the whole inserted line (Review Focus 5).
  - `u` after `x` restores the character.
  - `/needle` and Return moves to the match. `n` moves to the next one and wraps at the end of the file. A missing text shows `not found`, and the cursor stays.
  - Review Focus 1: a `:w` to a bad path such as `/NOPE/X` shows the error and keeps `[+]`.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.** An undo record keeps the changed lines and the cursor from before the change. One insert session, from entering insert mode to Escape, is one change.
- [ ] **Step 4: Run** `LC_ALL=C make test`, and once at the end of the plan `LC_ALL=C make test-all`. Expect PASS.
- [ ] **Step 5: Commit** `vi: undo and search`.

### Task 4: A lock for the C library's heap

The owner decided this after U3:
- **Now: option 1.** Interrupts are turned off around the C library's heap calls. On one CPU, with preemption only by the timer, that is a complete lock.
- **With an MMU: option 2.** A kernel mutex, recorded as a future ADR.
- **No user-space change at the switch.** Every program links the C library statically, so the switch must not need any program relinked.

**Files:**
- **Kernel:** the new calls (`kernel/heap.c` or a new small file); `kernel/exports.c`, with the calls appended at the end of the order; `kernel/include/kernel.h`.
- **The C library:** the code around `malloc`, `free`, `realloc` and `calloc` in `compiler/runtime/`.
- **Specs:** `spec/abi/kernel-v2.md` and `spec/abi/elf-v1.md` (the C library section).
- **ADR 0016:** a short note under the Amendment.
- **Tests:** kernel tests.

**Interfaces:**
- **Produces:**
  - **`U0 ProgramLock()` and `U0 ProgramUnlock()`.** They are kernel exports.
    - Today they are the kernel's nesting interrupt lock, `kernel_lock` and `kernel_unlock`.
    - They nest: a program may call `ProgramLock` again while holding it, and interrupts come back on only at the outermost `ProgramUnlock`.
    - Kernel calls made while holding the lock work as they do under `kernel_lock` today.
    - The spec says that a later kernel may make them a per-program mutex with the same names and meaning: one thread of a program at a time, nesting, held by a task.
  - **In the C library,** `malloc`, `free`, `realloc` and `calloc` bracket their heap work with `ProgramLock` and `ProgramUnlock`, including the paths that call `PagesTake` and `PagesGive`.

- [ ] **Step 1: Write failing tests.**
  - A program starts two threads that each `malloc` and `free` 2,000 blocks of mixed sizes while the timer preempts them. It then checks every block's contents and exits 0. The pool returns to its baseline.
  - *Amended at the final review (owner-accepted ruling):* the test, HEAPLOCK, uses 1,000 blocks per thread, not 2,000. At 2,000, `make test-kernel` neared the 60 s budget and reached the run's 700M `--max-clocks` limit. 1,000 still exposed the race deterministically without the lock.
  - The same program without the lock would be expected to corrupt its heap. Keep the test even if a corrupt run is not deterministic.
  - `ProgramLock` nesting: lock, lock, unlock leaves interrupts off, and the second unlock turns them on.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.** Add the ADR 0016 note: "The C library's heap lock is `ProgramLock`/`ProgramUnlock`, kernel calls, so that moving to a kernel mutex when an MMU arrives changes no program. That move is a future ADR."
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `libc: heap lock through ProgramLock and ProgramUnlock`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
