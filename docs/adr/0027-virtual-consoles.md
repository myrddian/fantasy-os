<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0027 · Virtual consoles

**Status:** Accepted. The owner decided on 2026-11-28 that virtual consoles are the only console model, used everywhere, as part of the [GUI shell design](../superpowers/specs/2026-11-28-gui-shell-design.md). Items marked *ruling* were decided by the writer.

## Context

Today the machine has one console. The runtime keeps a single cursor and attribute and writes text RAM directly (`compiler/runtime/console.c`), and the kernel's console exports wrap it under the kernel lock. Input is one 256-event queue that belongs to a single foreground task.

The GUI shell must show several programs at once, each in a pane, and SHELL must keep working exactly as it does on the text screen. The owner ruled out two console code paths.

This extends the console sections of [ADR 0011](0011-phase5c-kernel.md) and of `spec/abi/kernel-v1.md`.

## Decision

- **A virtual console is a kernel object:**
  - a grid of text-mode cells (character plus attribute), up to 128 × 64, with 80 × 30 the default (*ruling*);
  - its own cursor and attribute;
  - a 256-event input queue;
  - its own foreground task, which receives the queue;
  - a change counter, bumped by every write.
- **Every task has a console.**
  - A task started with `TaskRun`, `TaskRunWith` or `TaskSpawnFn` gets its starter's console, unless the starter has named another with `ConChildren`.
  - The kernel and the session program use the system console, console 1.
- **The console exports act on the calling task's console:** `Print`, the `cons32_*` console calls, `ConGoto`, `ConClear`, `ConPutAt`, `ConSize`, `GetEvent`, `GetChar`, `KeyAvail`, `EventAvail` and `TaskForeground`. Their behaviour on a console is today's behaviour on the screen, including scrolling and the queue emptying when the foreground task changes. One thing differs: a `Print` is no longer atomic (*ruling*). Interrupts are off around each character of `cons32_putc`, or each run of at most 32 characters of `cons32_puts` or of a `Print`'s formatted text, never across a whole call, so two tasks printing to one console can interleave between runs.
- **The physical text screen shows one console, the shown console.**
  - The kernel keeps text RAM and the CURSOR register a copy of the shown console. MCP's `console_read` and the `--text` export stay correct.
  - Keys and characters from the input FIFO go into the shown console's queue.
  - At boot the shown console is the system console, so a SHELL session looks and behaves as it does today, `run` and `&` included: a program started from SHELL shares SHELL's console.
- **New calls,** appended to the export order:

  | Call | Effect |
  | --- | --- |
  | `I32 ConCreate(I32 w, I32 h)` | Makes a console and returns its id |
  | `I32 ConFree(I32 id)` | Frees a console |
  | `I32 ConChildren(I32 id)` | Picks the console for the tasks the caller starts next; 0 means the caller's own |
  | `I32 ConCells(I32 id, U8 *buf, U32 len)` | Copies out the grid |
  | `U32 ConChanged(I32 id)` | Returns the change counter |
  | `I32 ConPush(I32 id, U32 event)` | Queues an input event |
  | `I32 ConShow(I32 id)` | Makes a console the shown one |
  | `I32 ConWhere(I32 *x, I32 *y)` | Reports the caller's cursor; the Lisp REPL reads the CURSOR register today |
  | `I32 ConPointer(I32 id, I32 on)` | Opts the console in to receiving pointer events |

  The exact semantics are in `spec/abi/kernel-v5.md` (*ruling*: the next kernel spec version).
- **Pointer events** reach a console only if it has opted in with `ConPointer`. The default is off, so existing programs that read events never see one.
- **Ownership.** A console belongs to the task that created it, and is freed when that task ends. The system console is never freed. Tasks still attached to a freed console move to the system console.
- **A new console's first task reads it** (*ruling*). A task started on a console other than the system console, while that console has no foreground task, becomes its foreground task, and its home task too when it has none. So the first program run on a new console reads it without a call from the task that made the console. The system console's foreground still comes only from the session program and `TaskForeground`.
- **The system console belongs to no task** (*ruling*). Any task may `ConPush` to it, `ConShow` it, opt it in with `ConPointer` and pick it with `ConChildren`, and `ConFree(1)` is -4. The cost, that any task can type into or show the session's console, is accepted until the MMU work gives the kernel a way to tell programs apart.
- **The rescue key.** Ctrl+Alt+F1 shows the system console, whatever else is shown. The kernel handles it in input, before any queue.
- **Bare-metal programs** without the kernel keep the runtime's direct console. `Panic` keeps writing text RAM directly.
- **MCP** keeps reading text RAM, which mirrors the shown console. MCP tools for consoles that are not shown come with the GUI shell, as a new documented record under ADR 0011's rule.

## Consequences

- The GUI shell is a client of these calls. It creates consoles, starts programs on them, draws their cells and pushes input. SHELL needs no change.
- Every console write now also updates a grid in RAM. Writes to the shown console still update text RAM as well. Some clock budgets in tests may move.
- `system/lisp/repl.c` stops reading the CURSOR register.
- A `Print` is no longer atomic: the output of two tasks on one console can interleave between characters, where the old kernel held the lock across a whole `Print`.
- Console output must not cost much more than the single-screen console did (*ruling*, 2026-11-29: within about 1.2 times, measured by `make bench-console`). So each grid's rows form a ring and a scroll blanks one row instead of moving the grid; the shown console's scroll still copies the screen, since text RAM has no ring, but a row at a time with interrupts on between rows and once per call. `Print` formats into a buffer and writes it in runs, and `cons32_putc` and `ConPutAt` store a cell without further calls. The table below gives the measured costs. Each console's input queue lives in the pool run of its grid, so a console that does not exist costs no memory.
- The kernel grew by about 4 KB for this, which the boot stage's check of the kernel turns into about 940,000 more boot clocks (some 60 ms).

  Clocks per call on the shown system console, from `make bench-console`, with the longest span with interrupts off in any call of the kind. The single-screen console is the kernel before this ADR; the first version is this ADR's first implementation.

  | Call | Single screen | First version | Ring grid |
  | --- | ---: | ---: | ---: |
  | `cons32_putc`, no scroll | 567 | 975 | 654 |
  | `cons32_puts`, 40 characters | 11,936 | 20,484 | 9,612 |
  | Newline that scrolls | 70,570 | 159,221 | 64,400–67,200 |
  | `Print` of a line that scrolls | 88,316 | 198,541 | 85,800–88,400 |
  | `ConPutAt` | 805 | 1,175 | 935 |
  | `ConClear` | 59,302 | 150,422 | 66,451 |
  | Longest span with interrupts off | 88,910 (a `Print`) | 159,152 (a scroll) | 7,936 (a 32-character run) |

  The ranges come from where the timer interrupts fall. The idle phase's own longest span, an interrupt handler, is about 1,100 clocks.

## Open items for the GUI shell

None of these is a defect of this decision's first version, but each is a gap the GUI shell plan has to close or rule on.

- **The rescue key under graphics.** The rescue key writes neither MODE nor graphics ownership: after `GraphicsAcquire` it changes text RAM that is not shown, so nothing visible happens. Under the GUI, which runs as the session program on console 1 in a graphics mode, console 1 is the GUI's own console, not SHELL's. The GUI plan decides the rescue key's target console and how it interacts with MODE and the graphics owner.
- **No cursor for another console.** `ConCells` copies only cells and `ConWhere` reports only the caller's cursor, so the shell cannot draw a pane's text cursor. It needs a call such as `ConCursor(id, *x, *y)`, or a header in front of `ConCells`.
- **A task cannot switch its own console.** A task's console is fixed when it starts. A single Lisp world in which one task owns several consoles, and the runtime picks the console per logical process, needs a call such as `ConUse(id)` for the caller.
- **Ownership is per task, not per program.** A console belongs to the task id that made it, so a helper thread that the shell or the Lisp world starts with `TaskSpawnFn` gets -1 on the main task's consoles.
- **No resize call.** Resizing a pane needs one, together with a resize event for the program in it.
- **Orphans land on console 1.** Tasks moved off a freed console write over console 1's grid, which under the GUI is the GUI's console. They can call `TaskForeground` there and take the session's keyboard, for example a SHELL in a freed pane that waits on a child, and a blocked reader cannot be found by console. The GUI plan needs a rule: end a freed console's tasks, give them a discard console, or restrict `TaskForeground` on console 1.
- **`ConCells` copies a row at a time,** with interrupts on between rows, so its latency is bounded, but a copy of a console that is being written can tear. `ConChanged` tells a caller to copy again. A row range would still save the GUI shell copying panes that did not change.

## Alternatives

| Alternative | Why not |
| --- | --- |
| A GUI-only console path beside today's screen console | Two code paths, which the owner ruled out |
| Consoles in a user-space server | Every console call becomes a message. Slower, and the kernel already serializes the console |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
