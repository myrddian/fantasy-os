# CONS-32 kernel ABI v5

Kernel ABI v5 adds virtual consoles ([ADR 0024](../../docs/adr/0024-virtual-consoles.md)) to both
kernel images: `build/kernel.c32n`, which otherwise keeps the [kernel v3 ABI](kernel-v3.md), and
`build/kernel-v5.1.c32n`, which otherwise keeps the [kernel v4 ABI](kernel-v4.md). Existing export
shims, the info-block version and the task-table format remain stable. A program that runs on one
console sees what earlier versions showed on the screen.
[Kernel ABI v4](kernel-v4.md) · [Console output v1](kernel-v1.md#console-output) ·
[Console input v1](kernel-v1.md#console-input) ·
[Text mode](../devices/mmio-v2.md#text-mode)

## Virtual consoles

A virtual console is a kernel object:

- a grid of text-mode cells, each a CP437 byte and an attribute byte, at most 128 × 64 and
  80 × 30 by default;
- its own cursor, a column x and a row y from 0, 0 at the top left, and its own attribute, `07`
  at first;
- a change counter, which every write bumps.

Console ids are 1 to 64. Console 1, the **system console**, is 80 × 30. The kernel makes it at
boot and never frees it.

Every task has a console. The idle task and the kernel task, and so the session program, have
the system console. A task started with `TaskRun`, `TaskRunWith` or `TaskSpawnFn` gets the
console of the task that started it. So a program that SHELL runs, in the foreground or with
`&`, writes SHELL's console. A task whose console no longer exists writes the system console.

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

Interrupts are off only around each change to a grid, never across a whole call: a `Print` of
several characters can be interleaved with another task's output to the same console between
two characters. `cons32_puts` reads each character of its string with interrupts off, so a fault
on a bad string is taken inside the export, and a task that traps there leaves no lock behind.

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
  changed are copied. Showing a console repaints the whole screen.
- Writes to a console that is not shown change only its grid.

So MCP's `console_read` and the `--text` export read the shown console. At boot the kernel selects
text mode, makes the system console, blank, and shows it, in place of the clear of
[boot step 4](kernel-v1.md#boot).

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
  the rescue key below has been taken out. Other event types, such as pointer events, are still
  discarded. An event that finds the queue full, or the console without a foreground task, is
  dropped. A task that waits in `GetChar` or `GetEvent` is woken by an event for the console whose
  foreground task it is, and by no other.
- **The home task.** The session program that `KernelMain` starts is the home task of its
  console, the system console, and gets that console's foreground. When a task ends, every
  console whose foreground task it was gives its foreground to its own home task, or to no task
  when it has none.
- **The rescue key.** Ctrl+Alt+F1 shows the system console, whatever console is shown, and
  repaints the screen from it. The kernel follows the FIFO's key events for Left Ctrl (SDL
  scancode 224), Right Ctrl (228), Left Alt (226) and Right Alt (230). A press of F1 (58) while a
  Ctrl key and an Alt key are down is the rescue key: it and the release of that F1 reach no
  queue. The Ctrl and Alt events themselves, and F1 without both modifiers, are queued as usual.

## Exports

`ConWhere` follows every earlier export, after `ProgramUnlock` in the v5.0 kernel and after
`SoundWait` in the v5.1 kernel, so no earlier shim moves. Its prototype is in `<kernel.h>`.
