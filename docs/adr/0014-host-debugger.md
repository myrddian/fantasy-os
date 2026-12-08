<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0014 · Host debugger window

**Status:** Accepted. Implementation follows the graphics delivery ([ADR 0013](0013-graphics-device.md)), because both change the desktop's presentation code.

## Context

CONS-32 is easy for an agent to inspect. MCP gives it memory access, native stepping, breakpoints, backtraces, decoded trap frames, and the kernel's crash record, task table and symbols ([ADR 0011](0011-phase5c-kernel.md)). A person at the desktop sees only the machine's own screen. The owner wants a way for a person to look inside the running machine, the way a debugger window does in an emulator or a disassembler like Ghidra.

This is separate from a user interface inside the machine, such as the MicroOS concept of a REPL, editor and file browser drawn by CONS-32 software. The debugger is host software. It watches the machine from outside, and it works even when the guest has crashed or has no operating system at all.

The owner decided:

- **Placement.** First, a second window inside `cons32-desktop`. Its panel logic reads the machine through one interface, so that a later attach mode can reuse it unchanged. In attach mode, a separate debugger, or an agent's MCP server, connects to a running desktop, and a person and an agent can look at the same live machine.
- **Look.** Workstation minimalism in the manner of the MIT CADR Lisp machine interface, crossed with high resolution and simple elements.
- **Font.** The existing original 8 × 16 CP437 font, drawn 1:1.

## Decision

### Goals

- A key toggles a debug window next to the machine window while a program or the kernel runs. Opening and closing it never changes what the machine computes.
- A person can pause, step and run the machine, set breakpoints, read and edit memory, follow the stack, and see tasks and the last crash. All of it is labelled with symbols where they are known.
- Every machine fact the window shows comes from the same `machine` package procedures that MCP uses. There is no second way to read the machine.

### Non-goals and anti-goals

- No changes to the hardware model, the ABI, the kernel or the guest. The debugger is pure host code.
- No overlapping windows, themes, colour schemes or toolkit look in version 1.
- The attach mode, the graphics and sound viewers and cross-references are later work. Version 1 must not prevent them.
- **Failures even if everything works:**
  - The debugger changes timing or results. For example, a pause that is not on a clock edge, or a read with a device side effect.
  - Panel code reaches into SDL or the desktop loop directly, which would block the attach mode.
  - A third copy of the disassembler or the symbol resolver appears.

### Architecture

**Machine interface.** A debug view package exposes everything the panels need:

- run state;
- pause, step-instruction, step-over, run-to-address and continue;
- breakpoints;
- the CPU and trap state;
- the I/O devices' current state;
- memory reads and writes;
- disassembly of a range;
- the stacks and frame chain;
- the kernel views;
- symbol resolution.

It wraps the existing `machine` procedures, which are the ones MCP uses, plus the decoder in `toolchain/native`. That decoder is moved into a shared package, not copied.

Memory reads are restricted to RAM. The I/O pane uses a separate machine snapshot that reads device state without a guest bus transaction. Breakpoints and pausing take effect on NATIVE dispatch edges, exactly as `run_until` does today.

**Panels.** A panel is a function of view state and the debug view. It draws through a small drawing layer of text, rules and inverse fills, and through `microui` for layout, scrolling and input. Every drawing procedure takes the adapter's `data` pointer as its first parameter, so nothing depends on `context.user_ptr`. Panels never call SDL. In the desktop, a debug window adapter supplies the drawing layer and the input. A future attach-mode debugger supplies its own.

**Execution.** While the debug window is open and the machine is paused, the desktop stops advancing clocks. When the machine runs, the desktop advances it as today. A breakpoint pauses it at the edge where the breakpoint is hit. Audio and video presentation go silent or freeze while paused.

The interactive desktop services the open debugger and attached clients at a varying clock
within each video frame. Sampling at vertical blank repeatedly selected the scheduler interrupt
during Robo Maze. Pause still stops at a native dispatch edge. Continuing a frame runs the
remaining clocks to the normal vertical blank for display and audio. Breakpoints and pending
step targets can stop either part of the frame early.

In a 40-pause replay during autonomous Robo Maze, the vblank loop stopped at
`sched_interrupt` 24 times and in Robo Maze five times. With the revised loop, 29 pauses
landed in Robo Maze and none at interrupt entry. During the same gameplay interval, the
independent clock sampler placed about 72% of active samples outside the kernel.

Step over and run to address never block a frame. Each sets a pending target, and the desktop's per-frame run services it within the frame's clock budget. Every operation reports why it stopped as one value:

| Stop | Meaning |
| --- | --- |
| `None` | The operation completed: one step, or a pending target was reached |
| `Breakpoint`, `Halted`, `Faulted` | A breakpoint was hit, or the machine halted or faulted |
| `Trapped` | A trap in a stepped-over call was delivered. The PC is the handler's first instruction |
| `Invalid` | A run to an address that can never be dispatched, because it is misaligned or outside RAM. Nothing ran |
| `Running` | A step over or run to set a pending target, which the per-frame run services |
| `Paused`, `Budget` | The per-frame run ran nothing because the view is paused, or its clock budget ended first |

Whenever the per-frame run stops a running machine for any reason other than `Paused` or `Budget`, the command row reports it, as it reports a command's result. A pending target that is reached reports `reached`.

### The look

- **Colour.** Black on white and nothing else. Selection, the current instruction and active buttons use inverse video. There are no gradients, shadows or rounded corners.
- **Tiled panes.** Panes have one-line titles and 1-pixel borders, and the dividers can be dragged. Version 1 has these panes:

  | Pane | Shows |
  | --- | --- |
  | Disassembly | Native code around a chosen address or the PC. Symbol labels and `name+offset`. Breakpoints are marked, and the current instruction is shown inverted |
  | CPU | NPC, the instruction address, DSP, RSP, FP, the stack limits and bases, IE, FAULT_VECTOR, the fault address, the phase and fault, and the trap frame when one is in use |
  | Memory | Hex and ASCII. Opens at an address or a symbol. Editing a word writes through the same rules as MCP `memory_write` |
  | Stacks | The data stack, on-chip entries included, and the caller chain from the return stack as a backtrace with symbols (ADR 0034) |
  | Tasks | The kernel task table and the last crash record, when the kernel info block is valid. Otherwise it says the machine runs no CONS-32 kernel |
  | I/O | Interrupt masks and line level, timer countdowns, input FIFO, disk transfer status, mailbox slots, video state and sound activity |

  The Disassembly pane also offers **Symbol details** in its context menu. `sym` follows the PC,
  `sym ADDR` pins an address, and `sym off` hides the extra rows. When the running kernel matches
  the supplied ELF object, the detail rows show the object symbol name and its section offset.

- **Bottom lines.** There are three. The last two follow the Lisp machine:
  - a command row, which holds the one-line command area after the prompt `> `, or the last result, and the word buttons at its right end;
  - a mouse documentation line, which says what each button does over the item under the pointer and shows only mouse help;
  - a who line, which shows run state, the clock, the current task, the PC and the presentation rate. The rate shows `-` until the first measurement.
- **Controls.** A small row of bordered word buttons at the right end of the command row: `Run`, `Pause`, `Step`, `Over` and `To`. A pressed button is drawn inverse. Each button runs the command of the same action through the same path as the command line, so its result lands in the command row. `To` runs to the selected disassembly line. Without a selected line it says `select a line first`. When the window is too narrow to keep 40 columns of command text, the buttons are left out.
- **Command area.** It accepts the same actions by name, for example `go 4002A0`, `mem SymLookup`, `break TaskRun` and `step 10`. `help` and `help 2` list the commands and the address rule, each page within 80 columns. ADDR is hex when the token is valid hex, with an optional `0x` prefix and 1 to 8 digits, so `ADD` and `BEEF` are numbers. Any other token is a kernel symbol name, and `@name` always looks a symbol up, so `@ADD` finds a function called `ADD`.
- **Resolution.** The window has its own size, a default of about 1600 × 1000, and can be resized. It is independent of the machine's display. Text is the 8 × 16 font at 1:1 in window points. On a high-DPI display the window renders at the whole number of device pixels per point, and the font is sampled nearest-neighbour, so each font pixel is a sharp square of device pixels. True 1:1 device pixels would be unreadably small on such a display. Layout, clipping and the mouse stay in points.

### Mouse and keys

- **Mouse buttons:**
  - Left selects. On a disassembly line it selects the line, which `To` runs to, and toggles a breakpoint. The selected line is marked `>` in the gutter, because inverse video already marks the current instruction. On a memory word it starts an edit.
  - Middle runs to here on a disassembly line. On a memory or stack word it follows the word's value: the Memory pane opens at the address the word holds, as a pointer is followed. Opening the word's own address would change nothing.
  - Right opens a small context menu on a disassembly line, and selects the line.
- **Keys:** the toggle key opens and closes the window. F5 runs, F10 steps over, F11 steps one instruction, and the command line takes typing. A held F10 does not start another step over while one is pending. Escape, Return and Backspace reach the panes as keys, each acting once per press, and a held key's repeats arrive as text. While the debug window has focus, keys never reach the guest. When the focus leaves the game window, the guest is sent the release of every key it holds, so no key sticks down.

### Provenance

`microui` (rxi, MIT licence) ships with Odin as `vendor:microui`. Using it needs a provenance row recording the Odin version, the licence and that CONS-32 does not vendor it, the same treatment SDL2 has today.

### Testing

- **Debug view.** Unit tests cover the debug view against assembled programs: breakpoints hit on dispatch edges, step-over across `CALL`, run-to-address, disassembly with symbols, and memory edits with the RAM-only rule.
- **Determinism.** A run that opens the debugger, pauses, steps and continues gives the same final state and clock count as a run without it.
- **Panels.** Panels are tested headlessly through the drawing-layer interface: the drawn text of each pane for a known state. The SDL adapter has a smoke test under the dummy video driver, as `make test-desktop` does today.

## Consequences

- People get the same view of the machine that agents have. The kernel, the REPL and games become debuggable without MCP.
- The disassembler and the symbol resolution become shared packages, which the MCP tools and any later debugger also use.
- The desktop gains a second window and a dependency on `vendor:microui`.
- The attach mode becomes a transport and an adapter, not a rewrite.

## Alternatives

| Alternative | Why not |
| --- | --- |
| A separate debugger process from the start | It needs a transport and protocol before anything is visible. The interface split keeps that path open |
| Drawing every widget by hand | It is more code for scrolling, text entry and layout, and gives no better result in this style |
| Dear ImGui or another full toolkit | It needs C++ bindings and a dependency outside Odin, and its look works against the minimal workstation style |
| A debugger drawn by CONS-32 software, inside the machine | That is the separate in-machine UI track. A host debugger must work when the guest has crashed |
| A web or browser UI | Another runtime and transport for a single-user desktop tool |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
