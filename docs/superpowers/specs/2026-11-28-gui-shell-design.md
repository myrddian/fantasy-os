<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# The CONS-32 GUI shell — design

**Status:** approved by the owner on 2026-11-28. Items marked *call* are the writer's choices. The owner accepted the writer's picks on the builder check's four open questions. Concept: [2026-11-28-gui-shell-concept.svg](2026-11-28-gui-shell-concept.svg).

## Intent

CONS-32 gets one GUI shell that a person lives in, with no separate "pro mode". It plays the role X plays on Unix: the kernel boots it directly as the session program from `/SYS/BOOT.CFG`, and it owns the screen, keyboard and mouse. SHELL stays as the text-mode fallback.

The experience is a Lisp machine's: several things on screen at once, keyboard-first, a live Lisp world as the main command line. It is also meant to be friendly and inviting for kids, in the spirit of PICO-8 and the owner's MicroOS concept art: colour, icons and creative tools.

**Why.** Today using the machine means typing exact `run` commands into a bare text shell. For example, ROBOLISP needs `run robolisp --seed /SOCCER.LSP /PLAY.LSP`, and it doesn't work if you forget a piece. The shell must make the machine pleasant to use and the Lisp world the natural place to work. Lisp is meant to run as well as native HolyC once the ABI and compiler work lands. Until then the shell must not depend on Lisp being fast.

## Goals

- **A tiled GUI shell, booted as the session.** It shows several programs at once in panes, grouped into activities ("frames") that a person switches between.
- **Themes change the look, never the behaviour:**
  - **Workstation.** The host debugger's look: black on white, 1-pixel rules, inverse-video selection, a mouse-documentation line and a who line (ADR 0014).
  - **Friendly.** Colour, rounded labels, icons, bigger buttons and an optional bigger font.
  - **"Lisp mode".** The Workstation theme with the Lisp world in the main pane.
- **A useful command line:**
  - Bare program names run, resolving through `/BIN`, then `/DEMO`, then the user's `BIN`.
  - History and Tab completion of names and paths.
  - Saved commands: `save soccer` remembers `robolisp --seed /SOCCER.LSP /PLAY.LSP`, and `soccer` runs it.
- **The Lisp world as a real command shell.** From the Lisp REPL a person can run `/BIN` programs with arguments and manage files.
- **A HolyC world,** a HolyC REPL, as the secondary world.
- **Interop in both directions.** Lisp calls native code: kernel calls, the C library and functions that HolyC or C programs export. Native code calls Lisp functions.
- **The first utilities, written mostly in Lisp:** a sprite editor (Aseprite-like), a SID-style synth editor, a tile editor and a friendly Lisp editor.
- **A home directory per user,** for example `/HOME/ENZO/`, holding the user's work, `BIN` and saved commands.

## Non-goals

- Overlapping or free-floating windows. The shell is tiled. A floating layer for menus and pickers may come later.
- Cartridge files. Work is ordinary files in the home directory.
- Run-time format conversion. Assets are stored in the hardware's own formats. Import and export are separate utilities.
- Making Lisp fast. That belongs to the ABI and compiler work.

## Anti-goals

These would count as failures even if everything else worked:

- A program behaves differently inside a pane than on the text screen.
- Two code paths for consoles: one for SHELL and another for the GUI.
- A theme that changes what a command or key does.
- A shell that is sluggish because it waits on Lisp.

## Constraints

- **Hardware and runtime:** the 1024 × 768 display (ADR 0013), the Blitter and Copper (ADR 0017), and the guest graphics and sound libraries LIBGFX and LIBSND (ADR 0020). The Lisp world (ADR 0018) already reaches them through `GFX.LSP` and `SND.LSP` (`device-call`).
- **Current memory model:** the ADR 0016 layout, the C library linked into each program, and `ProgramLock` (Plans M2 and U4).
- **Languages:** C or HolyC32 for software, Odin for hosts.
- **High-level code only.** The shell, the consoles, interop and the utilities are plain C, HolyC32 and Lisp, with no dependence on the CPU calling convention, frame layout or encoding. That rules out reading frames or return addresses, hand-written native code or microcode, and inline machine words. The CPU ABI changes in a few PRs, and the compilers, Lisp included, will optimise more aggressively. Code that has to be machine-specific lives only in a small, named kernel arch layer.
- **Compatibility** with old formats is not required yet.
- **Process:**
  - Every change needs its spec and an ADR where it reverses or extends an architecture decision.
  - `make test` stays under 60 s per target.
  - Long tests are opt-in.

## Approaches considered

**How windows behave.**
- **Chosen by the owner: tiled frames, Lisp-machine style.** Each activity is a full-screen frame split into non-overlapping panes, and the panes can be opened, closed and resized. It is cheaper to draw, fast enough for Lisp today and easy to keep tidy, and themes supply the friendliness.
- **Rejected: overlapping windows.** They cost clipping, redraw order and focus work.
- **Deferred: a floating layer on top of tiles.** It can be added later.

**How a program appears in a pane.**
- **Chosen by the owner: virtual consoles provided by the kernel, used everywhere.** Every task reads and writes its own virtual console, a character grid plus an input queue. The text screen shows the foreground one. The GUI shell shows many, one per pane. SHELL and every existing program run unchanged on the same code.
- **Rejected:** a GUI library that every program must be rewritten against, and programs drawing straight to the screen with no isolation.

**What the shell is written in.**
- *Call*, accepted by the owner: HolyC32 for now, because it must be fast before Lisp is. The shell hosts the Lisp and HolyC worlds rather than being one. Parts can move to Lisp once Lisp's speed catches up.

**Where creations live.**
- **Chosen by the owner: a home directory with hardware-format files.** Import and export are separate utilities.
- **Rejected:** PICO-8-style cartridges.

## The design

### 1. Virtual consoles (kernel)

- **The model.**
  - A virtual console is a kernel object: a character grid of cells (character plus attribute, the text-mode cell format) with its own size, cursor and attribute, plus an input event queue.
  - Every task writes through its console. The existing console calls act on the calling task's console: `Print`, `cons32_*`, `ConGoto`, `ConClear`, `ConPutAt`, `ConSize`, `GetEvent`, `GetChar`, `KeyAvail`, `EventAvail`.
- **Inheritance.**
  - A task started by another task gets the parent's console unless the starter gives it a new one.
  - The kernel calls for this are additive: create a console of W × H, attach one to a task being started, read a console's cells, push input into it, and learn which cells changed.
- **The physical text screen** shows the foreground console. The kernel copies its cells to text RAM, and keys go to it. SHELL uses this path with no GUI running. Behaviour on the text screen must not change.
- **The GUI shell** is a console's other presenter. It reads the cells of the consoles in its panes, draws them with the theme's font and colours, and pushes keys and mouse events into the focused pane's console.
- **Pixel consoles** are a second kind of console: an indexed pixel surface the program draws into, which the shell composites into a pane with the Blitter.
  - The Lisp media layer's display lease is replaced, inside the GUI, by drawing into the program's pixel console. The LIBGFX calls stay the same where possible.
  - Pixel consoles are needed by the first utilities, so they come with the GUI shell, not later.

### 2. The GUI shell (HolyC32)

- **The session program.** `/SYS/BOOT.CFG` names it. It falls back to SHELL as sessions already do.
- **Frames and panes.**
  - Each frame is a tiled layout of panes.
  - A frame bar along the top switches frames. It is a Select key in the Workstation theme and icon buttons in the Friendly theme.
  - Panes have title bars, 1-pixel or rounded borders by theme, and draggable dividers.
- **Fixed lines at the bottom:**
  - the command line;
  - the mouse-documentation line, saying what each button does over the item under the pointer;
  - the who line: user, theme, focused task, frame rate and free disk.
- **The command line:**
  - Bare names resolve through `/BIN`, `/DEMO` and the user's `BIN`.
  - History is kept per user. Tab completes names and paths.
  - Saved commands live in a plain-text file in the home directory, editable by hand. `save NAME` stores the last command, and `NAME` runs it.
  - Each command opens a new pane whose console the program inherits. The pane closes, or keeps its last output, when the program ends (*call*: it keeps its output until closed).
- **The Friendly theme's colour roles,** from the PICO-8-style 16 colours. Every pane uses the same chrome, and palette colours appear only in content.

  | Role | Colour |
  | --- | --- |
  | Desktop | dark grey `5f574f` |
  | Top and bottom bars | red `ff004d`, with light text `fff1e8` |
  | Frame icons | light on dark purple `7e2553`, the current one inverted |
  | Pane title strips | light grey `c2c3c7`, with dark-blue text `1d2b53` |
  | Pane bodies | dark blue `1d2b53` |
  | Command line | black |
  | Primary action, cursor and highlight | yellow `ffec27`, and red for the text cursor |
  | Pixel font | uppercase labels, as in PICO-8 |
| Icons | 8 × 8 pixel art, one per frame, pane title and file type, drawn in single theme colours on hard pixel edges, never anti-aliased |

- **Themes** are data files in `/SYS/THEMES/` (*call*). Each holds colours, a font choice, border style and icons, and is switched from the frame bar or with a command.
- **The home directory** is `/HOME/NAME/`, with the user chosen in `/SYS/BOOT.CFG` (*call*: one user for now, no login).

### 3. Lisp as a command shell

- **Running programs from the REPL.** The Lisp world can run a `/BIN` program with arguments and wait for it, for example `(run "grep" "-n" "KERNEL" "/README.TXT")`, with its output in the same console. It can also start one in a new pane.
- **File functions:** list, copy, move, remove and make directories, with the same results as the U3 tools.
- **The command line's saved commands** are visible from Lisp.

### 4. Interop

- **Lisp to native.**
  - A declaration names an exported native symbol and its argument and result types, and makes it a callable Lisp function.
  - Types cover integers, pointers, strings and buffers. Calls check types and signal Lisp conditions on a bad argument.
  - This generalizes what `device-call` does for the media layer.
- **Native to Lisp.** A native program looks up a Lisp function by symbol name in a running world and calls it through a gate, with integer, string and buffer arguments and an integer or string result. Errors come back as a status, never as a crash.
- This is new ABI surface, so it needs its own ADR and spec.

### 5. The HolyC world

- A HolyC REPL program: type a HolyC32 statement or definition, and it is compiled with the on-machine compiler and run in the world.
- It is secondary, and comes after the Lisp shell work.

### 6. The first utilities (mostly Lisp)

- **Sprite editor:**
  - paint indexed pixels;
  - palette;
  - frames;
  - saves in the hardware sprite or tile format.
- **Tile editor:**
  - tiles and a tile map;
  - saves in the BG map format.
- **Synth editor:**
  - sound-device instrument parameters, in the spirit of the SID: waveform, envelope and filter;
  - a play button;
  - saves the device's parameter format.
- **Lisp editor:** a friendly editor for Lisp sources, with indentation, matching parentheses and evaluating a form in the world.
- **Import and export utilities:** PNG or BMP to and from tiles, WAV or MOD to and from instruments, in `/BIN`.

## Decisions from the builder check

**The owner's answers:**
- **Full-screen programs.** A program that uses the scene engine, the Copper, a full-screen raster, `GraphicsAcquire` or `SoundAcquire` takes over the whole screen and sound while it runs. ROBOLISP is such a program. A key returns to the shell, and the program keeps running or is ended, the owner's choice at that moment. Pixel consoles cover LIBGFX raster drawing only, and the kernel's single graphics and sound ownership stays.
- **One Lisp world per session.**
  - The Lisp listener, extra listeners and the Lisp utilities are logical processes inside one world task, each with its own pane.
  - One task can therefore own several consoles, text and pixel, and the Lisp runtime picks the console per logical process.
  - Native-to-Lisp calls address that world.
- **The current graphics hardware.**
  - Pixel consoles are small RAM surfaces, composited by the CPU where the Blitter can't reach them.
  - The shell's theme uses palette entries 0–15. Editors edit entries 16–255, which every pane shares.
  - A hardware ADR, for more graphics scratch or a palette remap, comes later only if this proves too slow.
- **The command line always takes shell commands,** whatever the theme. Lisp forms go in the Lisp pane, so themes stay look-only.

**The writer's calls:**
- **Native to Lisp.** A call is a request queued to the world's task, which runs it at a safe point and replies, while the caller blocks with a timeout. Lisp never runs on a foreign task. The GUI shell doesn't make blocking calls into Lisp.
- **Pane resize.**
  - A pane's console is created at the pane's size, and `ConSize` reports it.
  - A resize changes the console's size and sends a new resize event in the `GetEvent` stream.
  - Programs that ignore the event keep working, clipped to the pane.
- **MCP.** It gets tools to list, read and type into virtual consoles, through a new documented, versioned console record, as an extension of ADR 0011's MCP rules. Tests can then drive the GUI session.
- **Rescue key.** A key combination switches the physical text screen to SHELL's console, a rescue path while the GUI runs. The kernel keeps a foreground console and routes raw input to the session program, and it now delivers pointer events to the GUI shell.
- **The HolyC world, first version.** Each input is compiled and run as a throwaway program through the on-machine `cons32cc` and `ld`, and nothing persists between inputs. Persistent definitions are a later ADR, the Phase 5d work.

## Order

1. Virtual consoles, with SHELL moved onto them. Behaviour is unchanged on the text screen.
2. The GUI shell, with pixel consoles, themes and the command line.
3. Lisp as a command shell, and interop from Lisp to native.
4. Interop from native to Lisp, and the HolyC world.
5. The utilities, each its own small plan.

Each step is its own plan, and its own ADR where an architecture decision is made: virtual consoles, pixel consoles, interop.

## Left to the builder

- **Kernel calls:** the exact names, signatures and memory placement of the virtual-console calls, within the model above.
- **Fonts:** the font sizes and bitmaps for the Friendly theme's bigger font.
- **Pane resizing:** the divider-drag details and minimum pane sizes.
- **Pane redraw:** how much of a pane is redrawn per frame, as long as the shell stays responsive at 60 fps with several text panes.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
