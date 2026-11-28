# 0025 · Virtual consoles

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
- **The console exports act on the calling task's console:** `Print`, the `cons32_*` console calls, `ConGoto`, `ConClear`, `ConPutAt`, `ConSize`, `GetEvent`, `GetChar`, `KeyAvail`, `EventAvail` and `TaskForeground`. Their behaviour on a console is today's behaviour on the screen, including scrolling and the queue emptying when the foreground task changes.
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
- **The rescue key.** Ctrl+Alt+F1 shows the system console, whatever else is shown. The kernel handles it in input, before any queue.
- **Bare-metal programs** without the kernel keep the runtime's direct console. `Panic` keeps writing text RAM directly.
- **MCP** keeps reading text RAM, which mirrors the shown console. MCP tools for consoles that are not shown come with the GUI shell, as a new documented record under ADR 0011's rule.

## Consequences

- The GUI shell is a client of these calls. It creates consoles, starts programs on them, draws their cells and pushes input. SHELL needs no change.
- Every console write now also updates a grid in RAM. Writes to the shown console still update text RAM as well. Some clock budgets in tests may move.
- `system/lisp/repl.c` stops reading the CURSOR register.

## Alternatives

| Alternative | Why not |
| --- | --- |
| A GUI-only console path beside today's screen console | Two code paths, which the owner ruled out |
| Consoles in a user-space server | Every console call becomes a message. Slower, and the kernel already serializes the console |
