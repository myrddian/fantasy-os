<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel ABI v5

Kernel ABI v5 adds virtual consoles ([ADR 0027](../../docs/adr/0027-virtual-consoles.md)) to the
[native v6 kernel](packed-native-v6.md), `build/kernel.c32n`, which otherwise keeps the
[kernel v4 ABI](kernel-v4.md). Existing export
shims, the info-block version and the task-table format remain stable. A program that runs on one
console sees what earlier versions showed on the screen.
Its idle task is the [kernel v4 idle task](kernel-v4.md#idle-task): after one yield it loops on
WAITIRQ, and before each WAITIRQ it finishes a pending repaint of the screen
([the shown console](#the-shown-console)). Boot output from the idle task goes to the system console.
[Kernel ABI v4](kernel-v4.md) · [Console output v1](kernel-v1.md#console-output) ·
[Console input v1](kernel-v1.md#console-input) ·
[Text mode](../devices/mmio-v2.md#text-mode)

Its successor, [kernel ABI v6](kernel-v6.md), adds `BlitWait` and the glyph plane's task-end rule,
and the console calls of the GUI session: `ConResize`, `ConCursor`, the kernel's console events
and `DiskFree`.

## Virtual consoles

A virtual console is a kernel object:

- a grid of text-mode cells, each a CP437 byte and an attribute byte, at most 128 × 64 and
  80 × 30 by default;
- its own cursor, a column x and a row y from 0, 0 at the top left, and its own attribute, `07`
  at first;
- a change counter, which every write bumps.

Console ids are 1 to 64. Console 1, the **system console**, is 80 × 30. The kernel makes it at
boot and never frees it. `ConCreate` makes the others, up to 63 of them
([the console calls](#the-console-calls)).

Every task has a console. The idle task and the kernel task, and so the session program, have
the system console. A task started with `TaskRun`, `TaskRunWith` or `TaskSpawnFn` gets the
console that its starter picked with `ConChildren`, or else the console of the task that started
it. So a program that SHELL runs, in the foreground or with `&`, writes SHELL's console. A task
whose console no longer exists writes the system console.

**Ownership.** A console made by `ConCreate` belongs to the task that made it, not to that task's
program, and is freed when that task ends, however it ends. The system console belongs to no
task. When a console is freed:

- if it was shown, the system console is shown in its place;
- its queue is emptied, and it loses its foreground task, home task and pointer opt-in;
- every task on it moves to the system console, which it writes and reads from then on, and a
  task blocked in `GetChar` or `GetEvent` on it is woken to look again: it then waits on the
  system console as v1 gives, until it is that console's foreground task and an event comes;
- a `ConChildren` choice of it falls back to the chooser's own console;
- its id is free for a later `ConCreate`.

**Grids.** The kernel takes a console's grid and its input queue from the page pool, as one
high run of `width × height × 2` bytes, rounded up to a word, plus 1,044 bytes for the queue,
rounded up to whole 4 KiB pages: 2 pages for 80 × 30 and 5 for 128 × 64. It gives the pages back
when the console is freed. They are the kernel's: no task's run table counts them, and
`MemInfo`'s `pool_pages_used` includes them. The system console's grid and queue are the
kernel's own and take no pool pages.

## Console output

The console exports `Print`, `cons32_print`, `cons32_vprint`, `cons32_putc`, `cons32_puts` and
`cons32_set_attr`, and the calls `ConGoto`, `ConClear`, `ConPutAt` and `ConSize`, act on the
calling task's console. Their effect on it is what
[console output v1](kernel-v1.md#console-output) gives on the screen:

- Output writes at the cursor with the console's attribute. Newline, carriage return, tab to the
  next multiple of eight and backspace move the cursor. Output past the last column wraps, and
  past the last row the grid scrolls up one row and the new bottom row is blanked, a space with
  the current attribute.
- `cons32_set_attr` sets the console's attribute.
- `ConGoto`, `ConClear` and `ConPutAt` take positions on the console's grid. A position off it
  changes nothing.
- `ConSize` stores the console's width and height, 80 and 30 for the system console.

`Print`, `cons32_print` and `cons32_vprint` format into a buffer of 64 characters and write each
full buffer, and the rest at the end, as `cons32_puts` writes a string. Interrupts are off only
around each run of at most 32 characters of output, or around one character of `cons32_putc`,
never across a whole call. A run ends after a character that scrolls the grid, so it scrolls at
most once. A `Print` or a `cons32_puts` string can be interleaved with another task's output to
the same console between two runs. `cons32_puts` reads each character of its string with
interrupts off, so a fault on a bad string is taken inside the export, and a task that traps
there leaves no lock behind. `Print` reads its arguments as it formats, with interrupts on, so a
fault on a bad `%s` string loses the text formatted since the last buffer was written.

A grid's rows form a ring, so a scroll blanks one row and costs the same on any console, whatever
its height. `ConClear` blanks the grid, and the screen if the console is shown, a few rows at a time
with interrupts off for each step of at most 240 cells (three rows of 80), and counts once in
`ConChanged`, with its last step, so a `ConCells` copy taken during a clear is seen to be stale.
Output from another task between two steps may survive it.

**Interrupt latency.** No console call keeps interrupts off for longer than one run of 32
characters, one row of a grid or of the screen, or one step of a clear, plus a constant. `make bench-console` measures
every console call's clocks and its longest span with interrupts off; at the time of writing the
longest is a 32-character run of `cons32_puts`, about 8,000 clocks (0.5 ms at 16 MHz).

### ConWhere

| Signature | Result |
| --- | --- |
| `I32 ConWhere(I32 *x, I32 *y)` | Stores the caller's cursor column at x and row at y; 0, or -4 |

`ConWhere` skips a NULL pointer. It returns -4 and writes nothing when either pointer's word is
not in RAM (`00000000–00FFFFFF`). It reads the cursor of the caller's console, so a program need
not read the CURSOR register, which shows only the shown console's cursor.

## The shown console

The text screen shows one console, the **shown console**, which is the system console at boot.
The kernel keeps text RAM and the CURSOR register a copy of it:

- The console's top-left 80 × 30 cells fill the screen. Screen cells beyond a smaller console are
  blank, a space with attribute `07`.
- A write to the shown console reaches text RAM before the call returns, and only the cells it
  changed are copied. Text RAM has no ring, so a scroll of the shown console repaints the whole
  screen from the grid, and so does showing a console. A repaint copies one screen row with
  interrupts off at a time. A call that scrolls finishes the repaint before it returns, after its
  last run, so a call that scrolls several times repaints once.
- A repaint that no console call finishes, as after the rescue key or after a shown console is
  freed when its owner ends, is finished by the idle task before it waits for an interrupt, and
  meanwhile by the timer tick, a row a tick. Every call that writes output, clears, frees or
  shows a console finishes a pending repaint before it returns, and `ConCells` before it copies.
- Writes to a console that is not shown change only its grid.

So MCP's `console_read` and the `--text` export read the shown console. At boot the kernel selects
text mode and makes the system console from the boot stage's text cells and cursor. It shows
that console in place of the clear of [boot step 4](kernel-v1.md#boot), preserving the boot
stage's progress messages.

`Panic` writes text RAM directly, at the CURSOR register's position with attribute `07`,
whatever console the caller has.

## Console input

[Console input v1](kernel-v1.md#console-input) holds on each console: every console has its own
queue of 256 events, its own foreground task, which alone reads the queue, and its own home task.
`GetChar`, `KeyAvail`, `GetEvent` and `EventAvail` read the calling task's console, and block or
answer as v1 gives for the one queue, with "the foreground task" meaning the foreground task of
the caller's console. A task whose console no longer exists reads the system console.

- **`TaskForeground(id)`** makes task id the foreground task of the caller's console, and leaves
  every other console's foreground as it was. Its checks and results are those of v1. A change
  empties that console's queue only; making the console's foreground task its foreground again
  changes nothing.
- **Delivery.** The input FIFO's key and character events go to the shown console's queue, after
  the rescue key below has been taken out. Its pointer events (types 2 and 3) go there too while
  that console has opted in with `ConPointer`, and are discarded otherwise, so a program that
  never opts in never sees one. Other event types are discarded. An event that finds the queue
  full, or the console without a foreground task, is dropped. `ConPush` queues an event as the
  FIFO's delivery would, on the console it names. `GetChar` and `KeyAvail` skip pointer events as
  they skip key events. A task that waits in `GetChar` or `GetEvent` is woken by an event for the
  console whose foreground task it is, and by no other.
- **The home task.** The session program that `KernelMain` starts is the home task of its
  console, the system console, and gets that console's foreground. When a task ends, every
  console whose foreground task it was gives its foreground to its own home task, or to no task
  when it has none.
- **A new console's reader.** A task started on a console other than the system console, while
  that console has no foreground task, becomes its foreground task, and its home task too when it
  has none. So the first program run on a new console reads it, and so does the next one after
  that one ends, without a call from the task that started it. The system console's input is
  unchanged: its foreground comes only from `TaskForeground` and the session program.
- **The rescue key.** Ctrl+Alt+F1 shows the system console, whatever console is shown, and
  repaints the screen from it. The kernel follows the FIFO's key events for Left Ctrl (SDL
  scancode 224), Right Ctrl (228), Left Alt (226) and Right Alt (230). A press of F1 (58) while a
  Ctrl key and an Alt key are down is the rescue key: it and the release of that F1 reach no
  queue. The Ctrl and Alt events themselves, and F1 without both modifiers, are queued as usual.
  The rescue key changes neither the display mode nor graphics ownership: it does not write MODE
  and neither ends nor suspends a task that holds the graphics with `GraphicsAcquire`, so in a
  graphics mode it changes text RAM, which is not on the screen, and nothing visible happens.

## The console calls

| Signature | Result |
| --- | --- |
| `I32 ConCreate(I32 w, I32 h)` | Makes a blank console of w × h cells, owned by the caller; its id, -4 or -3 |
| `I32 ConFree(I32 id)` | Frees a console the caller made; 0, -4 or -1 |
| `I32 ConChildren(I32 id)` | Picks console id for the tasks the caller starts from now on, 0 for its own; 0, -4 or -1 |
| `I32 ConCells(I32 id, U8 *buf, U32 len)` | Copies the grid into buf; the grid's size in bytes, or -4 |
| `U32 ConChanged(I32 id)` | The console's change counter, or 0 |
| `I32 ConPush(I32 id, U32 event)` | Queues an input event on the console; 0, -3, -4 or -1 |
| `I32 ConShow(I32 id)` | Makes the console the shown one; 0, -4 or -1 |
| `I32 ConPointer(I32 id, I32 on)` | Opts the console in to pointer events, or out for on 0; 0, -4 or -1 |

The codes are the kernel's: -4 for a bad id, size or buffer, -3 for no free console, and -1 when
the caller does not own the console. An id that names no console, 0 or out of 1–64 or free, is -4.

- **Who may call.** `ConFree`, `ConPush`, `ConShow`, `ConPointer` and `ConChildren` change a
  console, and give -1 for a console another task made. `ConChildren` also accepts the caller's
  own console. The system console belongs to no task: every task may push to it, show it, opt it
  in or out and pick it with `ConChildren`, and `ConFree(1)` is -4. `ConCells` and `ConChanged`
  read any console.
- **`ConCreate`.** w is 1 to 128 and h 1 to 64, and 0 for either takes the default, 80 or 30.
  The new console has the lowest free id, a blank grid of spaces with attribute `07`, its cursor
  at 0, 0 and attribute `07`, an empty queue with no foreground or home task, no pointer events,
  and is not shown. It is -3 when 64 consoles exist or the page pool has no run for its grid and
  queue. `ConCreate` blanks the new grid a row at a time with interrupts off for each row; until
  it returns, the console holds its id and pages, is freed if the caller ends, and every other
  call treats its id as naming no console. It is -3 too if the console is gone by then.
- **`ConChildren`** holds until the caller picks again, and starts nothing itself: each task the
  caller starts with `TaskRun`, `TaskRunWith` or `TaskSpawnFn` gets that console. A task starts
  with no pick, and its own console is used.
- **`ConCells`** copies the grid row by row, each cell its CP437 byte then its attribute byte, as
  text RAM holds them, up to len bytes. It returns the whole grid's size, `w × h × 2`, as
  `FileRead` returns the whole file's, and -4, copying nothing, when the bytes it would copy are
  not in RAM (`00000000–00FFFFFF`). Interrupts are off for each row on its own, so a write to the
  console between two rows can tear the copy, and `ConChanged` has then moved. It is -4, with
  the rows before copied, when the console is freed during the copy.
- **`ConChanged`** counts the writes to the console: each output character, and each `ConGoto`,
  `ConClear` and `ConPutAt` on the grid. `cons32_set_attr` and a position off the grid count
  nothing. A new console's counter is 1 after its first clear. It wraps modulo 2^32. A program
  that draws the console polls it and copies the cells when it moves. It is 0 for an id that
  names no console, and a live counter can also be 0 after it wraps, so a caller compares
  counters for inequality only and does not take 0 to mean the console is gone: `ConCells`
  answers that, with -4 for a console that is gone.
- **`ConPush`** takes a key (type 1), pointer (2, 3) or character (7) event word, and is -4 for
  another type. The event is queued as the FIFO's delivery would queue it: a pointer event only
  on a console that has opted in, and only while the console has a foreground task and room in
  its queue. It wakes that task if it waits. It is -3 when the event was dropped. The rescue key
  is the FIFO's, so a pushed Ctrl+Alt+F1 is queued as ordinary keys.
- **`ConShow`** makes the console the shown one and repaints the screen from it, as the rescue key
  does for the system console. Keys typed from then on go to it.

## Text pipelines

- `PipeCreate()` reserves one of sixteen streams for the calling task. It returns a positive
  handle or `KERR_NO_SPACE`. Each stream has space for 1,024 bytes and one reader and writer.
- `TaskRunPipe(path, args, input, output)` uses the same loader and argument rules as
  `TaskRunWith`. It prepares an interactive task and binds the given endpoints before it can
  run. Zero selects the normal console for that endpoint. The caller must own the handles.
  Invalid, double-bound or closed endpoints return `KERR_INVALID`.
  `TaskRunArgs` applies the same binding rules to [packed arguments](kernel-v2.md#programs).
- `PipeStart()` puts the caller's prepared pipeline tasks on the ready queue. `PipeWait(id,
  reader)` waits for that endpoint's task and returns its exit code, including after task-id
  reuse. A task ending closes its endpoints whether it returns, is killed or faults.
- `PipeClose(id)` releases the caller's reservation, ending any still-prepared tasks on that
  stream and closing unassigned ends. Running endpoints close on their own task's exit. The
  kernel cancels the attached tasks and releases reservations on owner exit. It reuses a stream
  only after both ends detach.
- `PipeInput()` tells a task whether its input is a pipe. `GetChar` reads bytes, `GetEvent`
  wraps them as character events, and both return −1 at end of input. `KeyAvail` and `EventAvail`
  are true when a read can return a byte or end of input. The reader blocks on an empty stream
  while the writer is open. The writer blocks when the stream is full. If the reader exits early,
  further output to that stream is discarded.
- `Print`, `cons32_print`, `cons32_vprint`, `cons32_puts` and `cons32_putc` output bytes to an
  attached stream. Console grid, device graphics, and input/output of separately spawned tasks
  retain their ordinary behavior.

### File output streams

- `PipeToFile(input, path, append, report_errors)` prepares a reader for an owned pipe and opens
  a guest file in the caller's current directory. `append` preserves any existing bytes. Both
  modes create a missing file. The caller runs `PipeStart` after a successful open and closes
  the reservation on failure. A failed open leaves prepared tasks unstarted.
- The reader appends buffered bytes to the exact version it opened or last wrote. A later
  replacement, append, rename, or deletion that changes the destination version stops the
  transfer with `KERR_BUSY`. A write failure preserves the prefix already written. `PipeWait`
  on the reader returns its file status. When `report_errors` is true, the reader also reports a
  write failure to its console, which lets the shell release a background command's reservation.
- `PipeOutput(id)` attaches the calling task as writer of an owned pipe. `PipeOutput(0)` closes
  that attachment and returns output to the console. Shell built-ins use it to keep their
  state changes in the shell task while sending their output to a file.

## Exports

`ConWhere` follows every earlier export, after `SoundWait`, the last of the v4 exports, so no
earlier shim moves. The console calls follow it, in the order
`ConCreate`, `ConFree`, `ConChildren`, `ConCells`, `ConChanged`, `ConPush`, `ConShow` and
`ConPointer`. Their prototypes are in `<kernel.h>`.
Later exports include `KernelRelease`, which returns an immutable `major.minor.patch+build`
string for the running kernel, and `PipeCreate`, `PipeClose`, `TaskRunPipe`, `PipeStart`,
`PipeWait`, `PipeInput`, `TaskRunArgs`, `PipeToFile`, and `PipeOutput`. Existing shims retain
their positions.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
