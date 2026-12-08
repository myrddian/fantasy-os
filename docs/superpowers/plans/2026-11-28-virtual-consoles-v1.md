<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Console Plan V1: Virtual Consoles — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement [ADR 0027](../../adr/0027-virtual-consoles.md). Every task reads and writes its own kernel virtual console. The text screen shows one of them. SHELL sessions behave exactly as today.

**Architecture:**
- **A kernel console module** holds the console objects: grid, cursor, attribute, input queue, foreground task and change counter. It is split into focused files: output, input, the screen presenter and the calls.
- **The kernel's console exports** stop calling the runtime's global console and write the caller's console instead.
- **The presenter** keeps text RAM a copy of the shown console.
- **Input** from the FIFO goes to the shown console's queue.

**Tech Stack:** C (kernel, in the compiler subset), HolyC32 and C test programs, POSIX sh MCP tests.

**Spec:** [ADR 0027](../../adr/0027-virtual-consoles.md) and the [GUI shell design](../specs/2026-11-28-gui-shell-design.md). Also read `spec/abi/kernel-v1.md` "Console input" and "Console output", kernel-v2, v3 and v4 (two kernel builds share the source: `build/kernel.c32n` and `build/kernel-v5.1.c32n`), and `spec/devices/mmio-v2.md` text mode.

## Global Constraints

- **Process:**
  - Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0027 before each task.
  - `LC_ALL=C make test` before each commit, and `make test-all` once at the end.
  - Never run `make test-selfhost`.
  - Each `make test` target stays under 60 s.
- **No visible change on the text screen.** Every existing console-dependent test passes unchanged: `kernel/shell.sh`, `console_api.sh`, `vi_session.sh`, the `tools_*.sh` scripts and the Lisp suites. The only allowed edit is a clock budget raised where a test reads the screen too early, recorded in the commit message.
- **Console limits:**
  - At most 128 × 64 cells, with 80 × 30 the default.
  - Console ids are 1 to 64, and id 1 is the system console.
  - Each queue holds 256 events.
- **Spec:**
  - New semantics go in `spec/abi/kernel-v5.md`, which kernel-v4 points to as its successor.
  - New calls are appended at the end of `kernel/exports.c`, in the order ADR 0027 lists them.
- **Bare-metal programs** without the kernel keep `compiler/runtime/console.c` unchanged. `Panic` keeps writing text RAM directly.
- **High-level code only.** Plain C with no calling-convention, frame or ISA assumptions: no `__builtin_rdctx` frame reads, no hand-written native or microcode, no inline machine words. The CPU ABI and compiler optimisations will change soon.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **A background job's output.** `run X &` from SHELL still prints on SHELL's screen, because the job shares SHELL's console.
2. **A console freed while a task uses it.** The task carries on, on the system console, and nothing crashes.
3. **Input to a console that isn't shown.** `ConPush` to it works and is never seen by the shown console. Typing on the keyboard never reaches it.
4. **Scrolling and attributes** on a console that isn't shown behave like the screen, and `ConCells` shows the scrolled grid.
5. **The rescue key.** Ctrl+Alt+F1 brings the system console back to the screen after `ConShow(other)`, and text RAM then matches its grid.

---

### Task 1: Console objects and per-task output

**Files:**
- **New in `kernel/`:** `vcon.c` and `vcon.h` (objects, grid writes, scrolling) and `vcon_screen.c` (the presenter).
- **Changed in `kernel/`:**
  - `console.c` and `console_api.c`, which use the caller's console;
  - `task.c` and `kernel.h`, for a per-task console and its inheritance;
  - `boot.c`, which creates the system console;
  - `exports.c`, for `ConWhere` only.
- **Lisp:** `system/lisp/repl.c`, which uses `ConWhere` instead of the CURSOR read.
- **Tests:** kernel tests in `kernel/test/vcon_test.c`.
- **Specs:** `spec/abi/kernel-v5.md`, covering output and `ConWhere`.

**Interfaces:**
- **Produces, for Tasks 2 and 3:**
  - `VConsole *vcon_get(int32_t id)`
  - `VConsole *vcon_of_task(Task *t)`
  - `void vcon_put(VConsole *c, uint8_t ch)`
  - `void vcon_present(VConsole *c)`, which copies the grid and cursor to the hardware when `c` is shown
  - `int32_t vcon_shown(void)`

  Each task has `Task.console`, an id, inherited at spawn.

- [ ] **Step 1: Write failing tests.**
  - A task writes `"AB\n"` through `cons32_puts`. Its console's grid holds `A` and `B` with attribute 07, and the cursor is at (0, 1).
  - Text RAM matches the grid, because the console is the shown one.
  - A child task spawned by that task writes to the same console.
  - `ConWhere` returns the cursor.
  - The Lisp REPL's backspace still erases the right cell (an existing Lisp test).
- [ ] **Step 2: Run** `LC_ALL=C make test-kernel`. Expect FAIL.
- [ ] **Step 3: Implement.** Scrolling works on the grid. The presenter writes only the cells that changed, or the whole grid after `ConShow`. Interrupts stay off only around grid updates, never across a whole `Print`.
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS, with every console-dependent test unchanged.
- [ ] **Step 5: Commit** `kernel: virtual console objects; per-task output`.

### Task 2: Per-console input, the shown console and the rescue key

**Files:**
- **Kernel:** `kernel/input.c`, split into the FIFO routing and the per-console queues if it grows.
- **Tests:** `kernel/test/input_test.c` and a new MCP test, `tests/integration/kernel/vcon.sh`.
- **Specs:** `spec/abi/kernel-v5.md`, covering input.

**Interfaces:**
- **Consumes:** Task 1's console objects.
- **Produces:**
  - each console's queue and foreground task;
  - `TaskForeground(id)`, which sets the foreground of the caller's console;
  - FIFO events, which go to the shown console;
  - Ctrl+Alt+F1, which calls `ConShow(1)`.

  Pointer events are still dropped until `ConPointer`, which comes in Task 3.

- [ ] **Step 1: Write failing tests.**
  - The existing input tests pass with the system console shown.
  - An event pushed into console 2's queue wakes only console 2's foreground reader.
  - Changing a console's foreground empties only that console's queue.
  - With console 2 shown, typed characters reach console 2's reader.
  - Ctrl+Alt+F1 (key events through MCP `input_push`) shows console 1 again, and SHELL's prompt is back on the screen (Review Focus 5).
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: per-console input; the shown console; the rescue key`.

### Task 3: The console calls

**Files:**
- **Kernel:** `kernel/vcon_calls.c` (new), `kernel/exports.c` and `kernel/include/kernel.h`.
- **Tests:** a test program `tests/kernel/programs/vcon.c` and `vcon.sh`.
- **Specs:** `spec/abi/kernel-v5.md`.
- **Docs:** README.

**Interfaces:**
- **Consumes:** Tasks 1–2.
- **Produces:** `ConCreate`, `ConFree`, `ConChildren`, `ConCells`, `ConChanged`, `ConPush`, `ConShow` and `ConPointer`, with the signatures in ADR 0027. Errors use the usual kernel codes:

  | Code | Meaning |
  | --- | --- |
  | -4 | A bad id, size or buffer |
  | -3 | No free console |
  | -1 | Not the owner |

- [ ] **Step 1: Write failing tests.** In `tests/kernel/programs/vcon.c`, run from SHELL:
  - **Run onto a new console.** It creates an 80 × 30 console, `ConChildren(it)`, and runs `/BIN/LS /BIN`.
  - **Read it back.** `ConCells` shows the listing in that console while SHELL's screen does not (Review Focus 1's opposite case, checked as well).
  - **Push input.** `ConPush` sends `q` to a `MORE` started there, and it ends.
  - **Track changes.** `ConChanged` rises with output.
  - **Show it.** `ConShow` puts the console on screen, and `console_read` then shows the listing.
  - **Free it while in use.** `ConFree` while a task uses the console moves the task to console 1 (Review Focus 2).
  - **Pointer events.** They reach a console only after `ConPointer(id, 1)`.
  - **Scrolling.** A console that isn't shown scrolls correctly (Review Focus 4).
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`, then once `LC_ALL=C make test-all`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: the console calls`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
