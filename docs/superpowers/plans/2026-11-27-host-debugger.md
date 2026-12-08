<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Host Debugger Window — Implementation Plan

> **As built.** All six tasks are done, and the final-review fixes are applied. The build differs from this plan where review rulings R1 to R8 changed it. [ADR 0014](../../adr/0014-host-debugger.md) and the README describe what was built.
>
> - **R1, Stop.** `Stop` also has `Trapped`, for a trap delivered in a stepped-over call, `Invalid`, for a run to an address that can never be dispatched, and `Running`, which `step_over` and `run_to` return. They set a pending target that `advance` services frame by frame, so they never block a frame. The view takes the ISA version from the loaded image.
> - **R2, Draw.** Every `Draw` procedure takes `data: rawptr` as its first parameter. `context.user_ptr` is not used.
> - **R3, commands.** ADDR is hex whenever the token is valid hex, with an optional `0x`. Any other token is a symbol, and `@name` forces a symbol lookup. A `help [2]` command lists the commands and the address rule, each page within 80 columns.
> - **R4, bottom lines.** There are three: the command row, holding the input after `> ` or the last result, then the mouse documentation line, which shows mouse help only, then the who line. The who line shows `- fps` until the rate is measured.
> - **R5, follow.** Middle on a memory or stack word follows the word's value, opening Memory at the address the word holds.
> - **R6, Escape.** Escape is a `debugui.Key`. The adapter sends Escape, Return and Backspace as key edges and their repeats as text, and each editor acts once per press.
> - **R7, HiDPI.** "1:1" means 1:1 in window points. The debug window is created high-DPI, the renderer is scaled by the whole number of device pixels per point, and the font texture is sampled nearest-neighbour. Layout, clipping and the mouse stay in points.
> - **R8, buttons.** The ADR's `Run`, `Pause`, `Step`, `Over` and `To` buttons sit at the right end of the command row. `To` runs to the disassembly line selected by a left or right click, marked `>` in the gutter.
> - **Desktop.** While the debugger is open, every stop of a running machine other than `Budget` and `Paused` is reported in the command row. Keys the guest holds are released when the game window loses focus or the debugger opens. A held F10 does not start another step over while one is pending.

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A CADR-style debug window inside `cons32-desktop`. A key opens it. It shows the running machine in tiled panes (disassembly, CPU, memory, stacks, tasks) and lets a person pause, step and break, without changing what the machine computes.

**Architecture:** There are three layers.
- **`simulator/debugview` (package `debugview`)** is the one interface the panels use to read and drive the machine. It wraps the existing `machine` debug and kernel procedures and the shared disassembler.
- **`simulator/debugui` (package `debugui`)** holds the panes, the bottom lines and the command line. It is drawn through a small drawing interface on top of `vendor:microui` and never calls SDL, so it can be tested headlessly and reused by a later attach mode.
- **`simulator/desktop`** adds the SDL adapter: the second window, the font texture, input routing and the pause-aware run loop.

**Tech Stack:** Odin, `vendor:sdl2`, `vendor:microui`, and the existing `machine` and `native` packages.

**Spec:** [ADR 0014](../../adr/0014-host-debugger.md). Also read [native ISA v3](../../../spec/isa/native-v3.md) (the trap frame), [kernel interface v1](../../../spec/abi/kernel-v1.md) (the records the Tasks pane reads) and the MCP debug section of the README.

## Global Constraints

- Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0014 before each task. `make test` and `make test-desktop` pass at every commit.
- Odin host code rules apply: build with warnings as errors, `-strict-style -vet-tabs -disallow-do` for new packages, files of 300/400 lines at most, procedures of 60/100 lines, and 120 columns.
- The hardware model, the ABI, the kernel and the guest do not change.
- Every machine fact comes from `machine` procedures that MCP also uses. Memory access is RAM only (`read_memory`, `write_memory`), so device registers are never read. Breakpoints and pauses take effect on NATIVE dispatch edges, as `run_until` does.
- There is exactly one disassembler (`native` package) and one symbol resolver (`machine.resolve_address`).
- Look, pinned:
  - Black on white only. Selection, the current instruction and pressed buttons are inverse video.
  - Panes have 1-pixel borders and a one-line title, with no rounding, colour or shadow.
  - The text is the original 8 × 16 font at 1:1. As built (R7), that is 1:1 in window points, with integer scaling on high-DPI displays.
  - The default window is 1600 × 1000 and resizable.
  - Version 1 has five panes (Disassembly, CPU, Memory, Stacks, Tasks), then the mouse documentation line, then the who line. As built (R4, R8), a command row with the word buttons comes first, so there are three bottom lines.
- Keys, pinned:
  - F12 opens and closes the window.
  - With the debug window focused: F5 runs or continues, Shift+F5 pauses, F10 steps over, F11 steps one instruction, and other typing goes to the command line.
  - Keys never reach the guest while the debug window has focus.
- Command line, pinned:

  | Command | Action |
  | --- | --- |
  | `run` | Continue |
  | `pause` | Pause |
  | `step [n]` | Step n native instructions, default 1 |
  | `over` | Step over |
  | `go ADDR` | Run until ADDR is dispatched |
  | `break ADDR` | Set a breakpoint |
  | `clear ADDR` | Clear a breakpoint |
  | `mem ADDR` | Show ADDR in the Memory pane |
  | `dis ADDR` | Show ADDR in the Disassembly pane |

  ADDR is a hex number or a kernel symbol name. As built (R3), a valid hex token is always a number, `@name` forces a symbol, and `help [2]` lists the commands.
- Mouse, pinned. On a disassembly line, left toggles a breakpoint, middle runs to that line and right opens a menu with "Run to here", "Toggle breakpoint" and "Show in memory". On a memory or stack word, middle opens that address in Memory. As built (R5), it opens the address the word holds.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **Opening, pausing, stepping and continuing never changes results.** The final state and clock count equal a run without the debugger. Owner: Tasks 2 and 6.
2. **The debugger can be used when the guest is broken.** That covers a halted or faulted machine, a machine with no kernel (a bare native image), an invalid info block, and the PC pointing at data. In each case the panes show what they can and say what they cannot, and none of them crashes. Owners: Tasks 2 and 5.
3. **Step-over a `CALL` into a function that recurses or traps** stops at the right return. A trap delivered to the kernel instead pauses where the CPU actually is. Owner: Task 2.
4. **Memory edits** at the end of RAM, at misaligned addresses or on device addresses are refused in the pane with a message, and the machine is unchanged. Owner: Task 5.
5. **Resizing the window very small or very large, and holding a key,** keep the layout sane and never pass keys to the guest. Owners: Tasks 4 and 6.

---

### Task 1: The shared disassembler and font

**Files:**
- Modify: `native/` (add `native/disassemble.odin`), `toolchain/native/main.odin` (use it), `tools/fontgen/main.odin` (a binary output), `Makefile`
- Test: `native/disassemble_test.odin`, the existing `tests/integration/native.sh`

**Interfaces:**
- Produces `native.disassemble(code: []byte, pc, version: int, buffer: []byte) -> (text: string, size: int)`. This is today's `disassemble_at`, moved unchanged, so `cons32-native dis` output stays byte-identical. It also produces `native.Instruction_Text { mnemonic: string, operand: Maybe(u32), size: int, valid: bool }` through `native.describe(code, pc, version) -> Instruction_Text`, so panes can lay out columns and label operands without parsing text.
- Produces `build/font8x16.bin`: 256 glyphs × 16 rows, one byte per row with bit 7 leftmost. `cons32-fontgen --bin` writes it from `assets/font8x16.txt`.

- [x] **Step 1: Write failing tests.**
  - `disassemble_test.odin`: every v3 opcode decodes and renders as the old output did. A context operand above 7 renders as `.word`. `describe` reports the operand and the size.
  - A Makefile check that `build/font8x16.bin` is exactly 4,096 bytes and matches glyph 'A' from the text file.
- [x] **Step 2: Run** `make test-native`. Expected: FAIL.
- [x] **Step 3: Implement.** Move the code, do not copy it, and make `cons32-native` call `native.disassemble`.
- [x] **Step 4: Run** `make test`. Expected: PASS, with `native.sh` output unchanged.
- [x] **Step 5: Commit** `native: shared disassembler; fontgen binary font`.

### Task 2: The debug view

**Files:**
- Create: `simulator/debugview/view.odin` (the `Debug_View` type and execution control), `simulator/debugview/state.odin` (CPU, trap and stack snapshots), `simulator/debugview/code.odin` (disassembly with symbols), `simulator/debugview/kernel.odin` (tasks, crash and symbol lookup), plus the tests `simulator/debugview/*_test.odin`
- Modify: `Makefile` (test target, wired into `make test`)

**Interfaces:**
- `Debug_View :: struct { machine: ^machine.Machine, paused: bool, ... }`
- **Execution:**
  - `pause(v)` pauses at the next NATIVE dispatch edge. It runs to that edge if the machine is mid-instruction.
  - `resume(v)`.
  - `step(v, n: int) -> Stop`.
  - `step_over(v) -> Stop`. For `CALL` and `CALLI` it runs until the instruction after the call is dispatched with RSP at least the value before the call. Otherwise it steps once.
  - `run_to(v, address: u32) -> Stop`.
  - `advance(v, clocks: u32) -> Stop` is the desktop's per-frame run. It stops at breakpoints, halts and faults.
  - `Stop :: enum { None, Breakpoint, Halted, Faulted, Paused, Budget }`. As built (R1), it also has `Trapped`, `Invalid` and `Running`.
  - Breakpoints go through `machine.set_breakpoint` and `machine.clear_breakpoint`.
- **Reading:**
  - `cpu(v) -> Cpu_State`, from `machine.inspect` and the trap frame.
  - `memory(v, address: u32, words: int) -> ([]u32, machine.Debug_Error)` and `write_word(v, address, value) -> machine.Debug_Error`.
  - `data_stack(v)` and `backtrace(v)`, each entry with a resolved symbol.
  - `code(v, address: u32, lines: int) -> []Code_Line { address, words, text, symbol: string, breakpoint: bool, current: bool }`.
  - `kernel(v) -> Kernel_State { valid: bool, error: string, tasks, crash }`.
  - `resolve(v, address) -> string`, giving `name+offset` or "".
  - `lookup(v, name) -> (u32, bool)`.

  The kernel view is cached per pause or step, so a frame redraw does not re-read every record.

- [x] **Step 1: Write failing tests** against small assembled `.version 3` programs and against `build/kernel.c32n` with `build/system.img`:
  - `step` and `step_over` across a `CALL`. Include recursion, where step-over of the outer call stops at the outer return, and a callee that traps, where it stops at the trap edge with Stop `Faulted`, or at the kernel handler if one is installed.
  - `run_to` an address.
  - `pause` mid-instruction lands on a dispatch edge.
  - `code` around the PC, with the right symbol labels and the breakpoint and current marks. Data words show as `.word`.
  - Memory edits at 00FFFFFC succeed. At 01000000, at a misaligned address and at F0000000 they return the error and change nothing.
  - `kernel` is valid on the real kernel, and says why it is invalid for a bare image.
  - **Determinism:** two runs of the kernel boot for 20,000,000 clocks, one straight and one with pause, step 50, a breakpoint hit, clear and continue. They end with identical `machine.inspect` state and clock count.
- [x] **Step 2: Run** the new test target. Expected: FAIL.
- [x] **Step 3: Implement.**
- [x] **Step 4: Run** `make test`. Expected: PASS.
- [x] **Step 5: Commit** `debugview: machine interface for the debugger`.

### Task 3: The drawing layer, style and layout

**Files:**
- Create:
  - `simulator/debugui/draw.odin` (the `Draw` interface and a recording implementation for tests)
  - `simulator/debugui/ui.odin` (the microui context, the monochrome style, text-width callbacks and the frame begin and end)
  - `simulator/debugui/layout.odin` (the five panes, draggable dividers, minimum sizes and the two bottom lines)
  - tests
- Modify: `docs/provenance/sources.md` (a `vendor:microui` row with the Odin version, the MIT licence from rxi, and the note that it is not vendored, as SDL2 is recorded)

**Interfaces:**
- `Draw :: struct { text: proc(x, y: int, s: string, inverse: bool), rule: proc(x0, y0, x1, y1: int), fill: proc(x, y, w, h: int, black: bool), clip: proc(x, y, w, h: int), data: rawptr }`. All coordinates are pixels, with 8 × 16 cells for text. As built (R2), each procedure takes `data: rawptr` first.
- `Ui :: struct { mu: mu.Context, layout: Layout, ... }`, with `ui_init(ui: ^Ui)`, `ui_frame(ui, input: Input, width, height: int, panes: Pane_Procs, draw: Draw)` and `Input :: struct { mouse_x, mouse_y: int, buttons: bit_set[Button], wheel: int, text: string, keys: bit_set[Key] }`.
- The minimum pane size is 10 × 4 text cells. Below the minimum window size of 640 × 400, panes stack without overlapping (Review Focus 5).

- [x] **Step 1: Write failing tests** with the recording `Draw`:
  - A frame with empty pane bodies draws five titled bordered panes, the documentation line and the who line, at pinned rectangles for 1600 × 1000.
  - Dragging a divider moves it and keeps the minimums.
  - 640 × 400 and 4000 × 3000 both lay out without overlaps.
  - Only black and white are ever requested.
- [x] **Step 2: Run.** Expected: FAIL.
- [x] **Step 3: Implement.**
- [x] **Step 4: Run** `make test`. Expected: PASS.
- [x] **Step 5: Commit** `debugui: monochrome drawing layer and pane layout`.

### Task 4: The command line, the bottom lines and input

**Files:**
- Create: `simulator/debugui/command.odin` (parse and execute commands against `debugview`), `simulator/debugui/lines.odin` (the documentation line and the who line), tests

**Interfaces:**
- `execute(v: ^debugview.Debug_View, ui: ^Ui, line: string) -> string` runs one command and returns a one-line result or error, which is shown in the documentation line until the next input.
- **Who line:** `RUN | PAUSED | HALTED | FAULTED`, the clock in decimal, the current task's id and name when the kernel is valid, `PC xxxxxxxx name+off`, and the presentation rate in frames per second.
- **Documentation line:** what L, M and R do over the item under the pointer, per the Global Constraints mouse table. Otherwise it shows the last command result.

- [x] **Step 1: Write failing tests.**
  - Every command, with a hex address and with a symbol name, both valid and invalid (an unknown symbol, a bad hex number, or `step 0`).
  - The who line in every run state, both with and without a kernel.
  - Documentation-line text for a pointer over disassembly, memory and empty space.
  - Holding a key produces repeated text only in the command line.
- [x] **Step 2: Run.** Expected: FAIL.
- [x] **Step 3: Implement.**
- [x] **Step 4: Run** `make test`. Expected: PASS.
- [x] **Step 5: Commit** `debugui: command line, mouse documentation and who line`.

### Task 5: The panes

**Files:**
- Create: `simulator/debugui/pane_code.odin`, `pane_cpu.odin`, `pane_memory.odin`, `pane_stacks.odin`, `pane_tasks.odin`, tests

**Interfaces:**
- Each pane is `pane_x(ui: ^Ui, v: ^debugview.Debug_View, rect: Rect)`.
- **Disassembly pane:**
  - The line format is `address  words  mnemonic operand  ; name+off`, followed by the operand's symbol when it is a code or data address.
  - The current instruction is inverse, and a breakpoint is marked `*` in the gutter.
  - It follows the PC on every stop, unless the user scrolled or used `dis`.
- **CPU pane:** every field named in ADR 0014, plus the trap frame when STATUS is 1.
- **Memory pane:**
  - 8 words per row, with ASCII alongside.
  - Clicking a word starts an edit, Enter writes and Escape cancels.
  - A refused write shows the error and leaves memory unchanged (Review Focus 4).
- **Stacks pane:** the data stack top first, then the backtrace with symbols.
- **Tasks pane:** the kernel task table, like the shell's `ps`, and the last crash record, or the reason the kernel view is invalid.

- [x] **Step 1: Write failing tests** with the recording `Draw`. Check each pane's drawn text for these states:
  - a running kernel;
  - a paused bare `.version 3` program;
  - a faulted machine;
  - the PC on data;
  - an invalid info block;
  - an edit at 01000000 being refused (Review Focus 2 and 4).
- [x] **Step 2: Run.** Expected: FAIL.
- [x] **Step 3: Implement.**
- [x] **Step 4: Run** `make test`. Expected: PASS.
- [x] **Step 5: Commit** `debugui: disassembly, CPU, memory, stack and task panes`.

### Task 6: The desktop integration

**Files:**
- Create: `simulator/desktop/debug_window.odin` (the SDL window and renderer, the font texture from `build/font8x16.bin` via `#load`, the `Draw` adapter, and SDL events turned into `debugui.Input`)
- Modify:
  - `simulator/desktop/main.odin` and `input.odin`: F12, focus routing and the pause-aware loop through `debugview.advance`. Audio is silent and the game window is frozen while paused.
  - `simulator/desktop/options.odin`: `--debug`, which opens the debugger at start, paused before the first instruction.
  - `tests/integration/desktop.sh`
  - README

**Interfaces:**
- `--debug` is added to the desktop usage. With `--once`, `--debug` is rejected, because a test would wait forever.
- When the debug window is closed, behaviour is exactly as today. Run results with `--once` and `--vblanks` stay identical.

- [x] **Step 1: Write failing tests.**
  - `desktop.sh` runs under the dummy video driver with a test hook that opens the debug window, renders one frame and closes. The frame dump of the game window is byte-identical to a run without the hook (Review Focus 1).
  - `--debug --once` is rejected with the usage line.
  - An Odin test of the event adapter shows that while debug has focus, a key goes to `debugui.Input` and none goes to `machine.push_key` (Review Focus 5).
- [x] **Step 2: Run** `make test-desktop`. Expected: FAIL.
- [x] **Step 3: Implement.**
- [x] **Step 4: Run** `make test` and `make test-desktop`. Expected: PASS. Also run `build/cons32-desktop --debug --disk build/system.img build/kernel.c32n` by hand and note what you saw in the report.
- [x] **Step 5: Commit** `desktop: the debug window`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
