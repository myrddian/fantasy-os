<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32

CONS-32 is a fictional 32-bit microprogrammable personal computer. Its long-term goal is a machine that boots into native HolyC32 and Lisp, lets people and agents change its microcode, and runs the same software in an emulator and on an FPGA.

This checkout implements the CPU v1 microprocessor with interrupts, a virtual machine with 16 MiB of RAM by default, and the Phase 5a personal computer platform with later sound and graphics extensions. It provides an indexed display with text mode and a tile and sprite scene engine, stereo sound, an interrupt controller and console access for hosts and agents. The [native stack ISA v6](spec/isa/native-v6.md) packs two instruction slots into each fetch word. The C17 CPU dispatches instructions to microcode and caches the top of the data stack on chip. Simple cached operations such as alternating `DUP` and `DROP` sustain one instruction per clock. Odin owns machine scheduling, the tools, the desktop and MCP. See the [coding standard](docs/coding-standard.md) for formatting and implementation rules.

## License

Copyright © 2026 Enzo Reyes.

CONS-32 is licensed under the [GNU General Public License, version 3](LICENSE) or any
later version (`GPL-3.0-or-later`), except for the components listed below and material
with its own license.

The following components are licensed under the
[GNU Lesser General Public License, version 3](COPYING.LESSER) or any later version
(`LGPL-3.0-or-later`).
The LGPLv3 incorporates the terms of the GPLv3.

- [C and HolyC32 compiler and runtime (LIBC)](compiler/LICENSE.md)
- [Guest graphics library (LIBGFX)](system/libgfx/LICENSE.md)
- [Guest sound library (LIBSND)](system/libsnd/LICENSE.md)

Assets and files that need to stay byte-for-byte intact carry their notices in
[REUSE.toml](REUSE.toml). See [source provenance](docs/provenance/sources.md) for
third-party material and dependencies.

## Build and run

The reference configuration is macOS arm64 with Xcode 27.2 (27B52), Apple Clang 21.0.0 (clang-2100.4.1.1), Odin `dev-2026-06:285f6d87b` and GNU Make 3.81. Protocol tests use jq 1.7.1. Compatible toolchains can be selected with `CC`, `AR` and `ODIN`. The desktop target also needs `sdl2-config` and a system SDL2-compatible library. The core builds without SDL2. The system disk build also uses Python 3 to generate demo art and music.

```sh
make
make demo
make demo-phase1
make demo-phase2
make demo-phase3
make demo-phase4
make demo-phase5a
make test
```

On macOS with Clang's profiling runtime, `make` builds a profile-guided CPU simulator by default.
The first build runs Robo-Soccer and the graphics panel headlessly on small training disks, then
compiles the CPU and memory model using the measured branch frequencies. Later builds reuse the
profile under `build/pgo/` until its inputs change. The guest clock stays at 16 MHz. Use
`make CPU_PGO=0` for an untrained build. Other host platforms use the ordinary optimized CPU build.
The profile merge uses `xcrun llvm-profdata`; set `LLVM_PROFDATA` to select a matching tool.
[Measurements on M1 Max and M5 Max](docs/research/cpu-simulation-pgo-2026-12-01.md)

`make test` runs the structure check and the per-commit suites. `make test-slow` runs the longer kernel shell, session boot, page pool and guest toolchain cases, plus the saved Lisp world tests. `make test-all` adds desktop and media checks to both suites and runs once before a branch is offered for merge. Run `make test-selfhost` only when asked.

`make test-emulator-performance` measures 120 warm vblanks each of a fixed Robo-Soccer duel and the
1024 × 768 panel. It reports guest MHz and p99 host time per vblank. Run it on its own for comparable
timings. Set `CONS32_EMULATOR_MIN_MHZ=16` to enforce the real-time throughput floor on a dedicated host.
`CONS32_EMULATOR_GRAPHICS=v2` (or `make bench-emulator-v2`, which is not part of `make test`) creates the machines with the oracle sizes of [LIBGFX v3](spec/abi/libgfx-v3.md#residency-and-capacity) and counts `FRAME_PUBLISHED` as progress. Both workloads draw through LIBGFX, which has no V2 driver yet, so the run stops at its readiness check and says so; any other value is a usage error. The other bench tools stay V1.
[Proposed reference host and desktop criteria](docs/adr/0025-emulator-realtime.md)

The built-in boot demo halts at `uPC=009` after 9 clocks with `A2=3`. The Phase 1 demo assembles [dispatch.uasm](examples/dispatch.uasm), selects table entry `0x21`, calls and returns from a micro-subroutine and halts at `uPC=006` after 8 clocks with `A2=1`.

The Phase 2 demo assembles [memory.uasm](examples/memory.uasm), traces a full RAM write, a masked write and a readback, and halts after 13 clocks with `A2=0xFFFF01FF`.

To assemble and inspect a program directly, run the following commands. The [microassembly and image reference](spec/microcode/format-v1.md) describes the syntax and encoding.

```sh
build/cons32-microasm examples/dispatch.uasm > build/dispatch.c32u
build/cons32-monitor build/dispatch.c32u
```

## Start the Lisp REPL

From the repository root, build the kernel and open the CONS-32 desktop.

```sh
make build/cons32-desktop build/kernel.c32n build/kernel.o build/system.img
mkdir -p "$HOME/.cons32"
test -e "$HOME/.cons32/work.img" || cp build/system.img "$HOME/.cons32/work.img"
build/cons32-desktop --disk "$HOME/.cons32/work.img" --symbols build/kernel.o build/kernel.c32n
```

In the desktop window, type this at the guest `/>` prompt to open the native REPL.

```text
run lisp
```

The system image includes the compiler, prelude, and conditions caches built from this checkout.
At `LISP>`, enter `(+ 20 22)` to get `42`. Type `:quit` to return to the guest shell.
Use `run lisp --seed` for compiler bootstrap and maintenance.

Run a Lisp program with `/WORK/APP.LSP ARG` or `lisp /WORK/APP.LSP ARG`.
Lisp compiles the source to native code before running it in a fresh world. Later runs reuse
the compiled module while the source and toolchain versions match. The program receives its
path and arguments in `*ARGV*` and exits back to the shell. Use `--repl SOURCE...` to load
startup files and stay at a bootstrap REPL.

Load a project with `:load /WORK/CHECK.LSP`. Use `:describe NAME` to inspect a symbol
and `:find-definition NAME` to locate the definition installed in this REPL. An edited
source file is marked stale until you reload the definition.

From the guest shell, `run lisp --batch /WORK/CHECK.LSP /WORK/CHECK.JSON` evaluates the
file in a fresh native Lisp world and writes a JSON result. MCP clients can upload the
source with `fs.write` and retrieve the report with `fs.read`. The report includes the
source version so the client can check that it ran the intended revision.

### Edit with Emacs

At the guest shell, run `emacs /WORK/NOTES.LSP`, or `emacs` for a scratch buffer.
Type normally, press **Ctrl-x Ctrl-s** to save and **Ctrl-x Ctrl-c** to exit.
**Ctrl-x Ctrl-f** visits another file and **Ctrl-x b** switches between open buffers.
**Ctrl-Space** sets the mark, **Ctrl-w** cuts the region and **Ctrl-y** yanks it.
**Ctrl-s** searches as you type. The guest command `help emacs` lists the bindings.

The editor runs native CONS-32 Lisp. Press **Esc :**, type `(+ 20 22)` and press
**Enter** to see `42` in the echo area. To bind Ctrl-t to a new command for the
session, evaluate each of these forms there. Press Ctrl-t to insert the greeting.

```lisp
(defun greet () (em-insert "Hello from Lisp"))
(setf (gethash 20 *em-map*) 'greet)
```

The editable source is on the system disk at `/LISP/EMACS.LSP`. From the native
Lisp REPL, use `:load /LISP/EMACS.LSP` and `(emacs "/WORK/NOTES.LSP")` to run
the source in that world. The shell command loads the precompiled editor module.

### Lisp demos on the system disk

At the guest shell, use `run robolisp` for [Robo-Soccer](examples/lisp/robo-soccer/README.md),
or `run maze` for the [native Lisp demo menu](examples/lisp/README.md). The menu includes
text maze evolution, first-person 3D, Star Seeker sprites and music, and a concurrent
graphics and sound demo. `run more /DEMO/README.TXT` lists the bundled demos.

### Play Railball

Run `make play-railball` from the repository root, then enter `run railball` at the guest
shell. The demo match starts automatically. Press **Enter** to lead Volt against Cinder.
Use the **arrow keys** to skate and **Space** to shoot when carrying the puck or dash without it.
Skaters build up speed, lean into turns, and skid a short distance when you release the arrows.
Skate into an opponent to body-check them. A square hit makes them stumble, and a hard
check can jar the puck loose for either team to chase. At full closing speed, a check can
knock a skater off their feet. They slide on the ice and bounce off any boards they hit before
bracing on a glove and pushing back up. The struck board flexes at the point of contact,
and the hardest impacts kick a fan of ice chips back across the rink.
Hold **Up** or **Down** to place a shot toward either post. **X** passes to a teammate
and **M** toggles sound. Press **Esc** to return to the shell. Play to seven goals or to
the end of the 90-second clock. Press **Enter** for a rematch.

The camera follows play across a 480 × 256 rink in a 320 × 192 viewport, with the
scoreboard fixed above it. The CONS-32 tile background and hardware sprites scroll
together on vblank. Each skater uses a hand-drawn 24 × 32 sprite with team colors,
helmet and armor details, and articulated limbs. The 12-frame stride bends the knees,
leans into the push, and swings the arms. A shot winds up overhead, a pass pushes off
low with both hands, and a dash starts with a crouch and lunge. Shots and passes release
the puck on their release pose. An original eight-bar breakbeat loops under play. Skaters
grunt on dashes and checks, and the crowd reacts to knockdowns and goals. An 8-bit, radio-filtered announcer
calls “three, two, one” with the rink display, then “go” on the faceoff whistle. A longer
“goal” cuts through the crowd when either team scores. The PA also counts down the final
three seconds before the buzzer. **M** mutes the full mix.
`make test-railball` exercises the game through the emulated devices.

### Play Robo Maze

Enter `run robomaze` at the guest shell. The animated title screen offers **New Game**,
**Resume** and **Quit**. Choose with the arrows and Enter, or press **N**, **R** or **Q**.
New Game and Resume let you pick one of three save slots. Each new game picks a seed. Press **E** on the factory board to edit
the bot's system Lisp source. This pilot turns right when its forward sensor sees
a wall.

```lisp
(defun bot ()
  (if (eq (scan 1 :ahead) :wall) :right :forward))
```

Try `(scan 2 :left)` for the tile two squares to the robot’s left, or
`(scan 0 :centre)` for the tile under its wheels.

Click **Scan**, **Heading**, **Target** or **Actions** in the editor’s right sidebar for a Lisp example
and a question to try. Click a square or a direction arrow on **Scan** to see the Lisp call and its
reading on this floor. On **Heading**, click right to turn the practice robot from north to east
and watch `(heading)` change from 0 to 1. On **Target**, compare the goal before and after
tagging the relay. On **Actions**, watch a motor command move or turn the robot.
**F1** changes the topic, the arrow keys explore it, and **Tab** returns the keys to the editor.
**F4** opens the Pilot Manual in its own in-game window. Browse the Lisp reference,
look up an error and its repair, or choose one of three example robots. Click **Copy example**,
close the manual with **Esc**, then use **Ctrl-A** and **Ctrl-V** to replace the draft.
If a build fails, the editor scrolls to the source location, marks the line with **!**,
and places the cursor at the offending input. Editing the draft clears the old marker.
**F2** applies the source and pauses. Press **N** for one decision and inspect the
last scan, action and factory event. **F5** in the editor applies and runs. Tag the
relay, then ride the lift. Every floor combines twelve hand-authored rooms using the run
seed. Dispatch Bay gives the starter pilot a short delivery lane. Press **R** to retry the
current floor from the dock with your pilot and its Lisp memory. A 640 × 480 hardware tile and sprite scene sits inside the
1024 × 768 control display. The title and three floor themes pair eight-channel tracker samples with two live SID-style
voices. Raster Bloom runs at 132 BPM. Clockwork Courier, Glass Relay and Arc Furnace follow
on the factory floors. Press **M** on the board to mute or unmute the mix.
[Sound hardware and playback measurements](docs/research/robo-maze-sound.md)

Press **T** to evolve a sensor policy and review it in the editor. **G** starts a
seeded run. **S** saves the applied program, learned state and progress to the selected
slot. Choose **Resume** on the title screen to load it. **H** opens the Pilot Manual from the board. [Bot API and player guide](examples/lisp/robo-maze/guide.txt) ·
[Concept art](examples/lisp/robo-maze/concept.png)

### Lisp graphics and sound

Choose option 4 in the `run maze` menu. One native Lisp worker animates the raster while
another plays the included MOD with a resident sample effect. The REPL remains available
while they run. Enter `(av-stop)` to close both sessions, then `:quit` to return to the shell.

The demo opens the 640 × 480 text-overlay mode so the prompt stays visible. A program can
select the default buffered 1024 × 768 raster with `(device-call :gfx-open 0 0)`.
The system disk installs packed LIBC, LIBGFX and LIBSND objects. Guest C and HolyC32 programs
compile with `run CC` and pass the device libraries they use to `run LD`.
[Graphics ABI](spec/abi/libgfx-v1.md) · [Graphics panes](spec/abi/libgfx-v2.md) · [Sound ABI](spec/abi/libsnd-v1.md)

LIBSND's synth clip catalog builds reusable arpeggios, vibrato, pitch and pulse
sweeps, tremolo, and tone-to-noise effects for one voice. The library schedules
the clip and delegates eligible writes to the sequencer. [Synth clip guide](docs/research/libsnd-sid-effects.md)

[Typed Lisp device calls](spec/abi/lisp-devices-v1.md)

### Use the Lisp graphics and sound modules

Enter `run lisp` at the guest shell. Load the two source modules at the native Lisp prompt.

```text
:load /LISP/GFX.LSP
:load /LISP/SND.LSP
```

Loading compiles and installs the definitions. Open a session when the program is ready to use its device.

```lisp
(gfx-open :buffered-640 :text-overlay)
(gfx-palette-set 12 16711680)
(gfx-fill 24 176 96 48 12)
(gfx-present)
(gfx-close)
```

`(gfx-open)` selects the buffered 1024 × 768 raster. Use `gfx-with-session` with a thunk
when the display should close on return or unwind. Bitmaps use `gfx-make-bitmap`,
`gfx-upload-bitmap`, `gfx-blit`, and `gfx-free-bitmap`.

For sound, the process that opens the session also services its deadlines. Call `snd-service`
from that process after starting music or queueing effects. A separate process can draw or use
the REPL. `snd-with-session` closes the session and releases its resources on return or unwind.
Enter each of these forms on its own line to play a MOD for 120 service steps.

```lisp
(snd-open)
(snd-load-music "/MUSIC/TEST.MOD")
(snd-play-music)
(dotimes (i 120) (snd-service))
(snd-close)
```

Use `snd-upload-pcm` with an in-memory byte vector and `snd-play-sample` or `snd-queue-sample`
for effects. Use `snd-queue-sample-clip` with `snd-sample-event` to automate sample pitch,
volume, pan and retriggers. Join media workers and clear resource handles before saving a Lisp band.
[Module contracts](spec/abi/lisp-media-v1.md)

### Native Lisp and saved worlds

At the guest `/>` prompt, type `run lisp` for the native Lisp world. The first run on a fresh
disk can rebuild the compiler and libraries inside CONS-32. Reopen the same work image to reuse
the compiler or resume a saved world.

Try `(car 5)` to see the logical frames and available restarts. At `DEBUG>`, type
`USE-VALUE (42)` to supply a cons or `ABORT` to return to the top-level prompt.
`(/ 84 0)` also offers `USE-VALUE`, such as `USE-VALUE 2`. Named restarts take an optional
argument list. Batch probes may start Lisp with `--no-debugger` to report errors directly.

The REPL accepts UTF-8 source and uses the guest's console font for display.
`make test-lisp` exercises the interpreter, collector, seed compilation to native code
and conditions through MCP. `make test-lisp-conditions` checks the debugger, real guarded
native divide recovery, and fixed-point samples.
`make test-lisp-desktop` verifies native Lisp and warm boot in SDL. The full guest compiler rebuild
and desktop cycle run on demand through `make test-lisp-desktop-rebuild`.
[Implementation plan](docs/superpowers/plans/2026-11-27-lisp-world.md) ·
[Verification commands and measurements](docs/superpowers/plans/2026-11-27-lisp-world-verification.md)

## Run native assembly

The Phase 3 example builds a tagged pair, calls a subroutine, reads both fields and leaves 42 on the data stack. See the [native ISA and calling convention](spec/isa/native-v1.md) and the [microcode handlers](microcode/native/stack.uasm).

```sh
build/cons32-native asm examples/pairs.s32 > build/pairs.c32n
build/cons32-native disasm build/pairs.c32n
build/cons32-monitor --native build/pairs.c32n
```

The Phase 3 demo halts after 85 clocks. The monitor shows native instruction dispatches and the final stack state. Add `--trace-micro` to see the individual microinstructions and bus responses. Native images also work with clock budgets and snapshots. A restored snapshot uses the microinstruction trace.

## Phase 4 desktop and devices

`make play-phase4` opens the 640 × 480 indexed display and runs a native program that paints a band. Press a key in the window to change its colour and play a tone. Release the key to restore the colour and mute the tone. You can build the desktop separately with `make desktop` and launch `build/cons32-desktop [--once] [--debug] [--ram-mib N] [--graphics v1|v2 ...] [--disk FILE [--disk-out FILE]] [--symbols KERNEL.o] PROGRAM.c32n`. Mounted images save in place by default. Use `--disk-out FILE` for a separate destination or
`--disk-volatile` for a disposable session. `make test-desktop` exercises the SDL presentation and audio paths using dummy host drivers.

The desktop title and debugger status line show **HOST_MAX_CPU** in MHz. Every 60 complete running
frames, the desktop reports the lowest observed ratio of guest clocks to host work time in a frame.
Work includes input, simulation, graphics and audio queuing. The timer stops before the frame pacer
sleeps. A reading of 32 MHz is roughly twice the capacity required by the fixed 16 MHz target on
that workload. Later host stalls can still empty the audio queue. Pausing retains the last complete
reading. A batch run with `--once --vblanks N` prints the estimate to standard error on exit, using the available
frames when fewer than 60 complete.

`make demo-phase4` runs the terminating peripheral demo in the monitor and writes `build/devices.ppm`, `build/devices.wav` and `build/devices.img`. The [MMIO specification](spec/devices/mmio-v8.md) covers the current device map, including eight sample channels, eight SID-style synth voices, 2 MiB of private sample RAM, and interrupt source 5 for sample end events.

The monitor accepts `--disk FILE` to load and save a 32 MiB image. It also accepts
`--disk-out FILE` for a separate destination or `--disk-volatile` for a disposable run. An image of any other size is refused. Use `--frame FILE` for a PPM at the selected RASTER size (it includes the text plane when visible under MODE), `--text FILE` for the 80 × 30 text grid as 30 UTF-8 lines and `--wav FILE` for the entire run as signed 16-bit stereo PCM at 44,100 Hz, up to 60 seconds. All paths are supplied on the host command line. The guest operates on the emulated devices.

WAV recording drains the audio queue as the machine runs. A recording started with `--restore` begins with any queued frames in the snapshot. A snapshot saved during a WAV recording has an empty audio queue.

## Phase 5 sound programs

Start either demo directly in the desktop.

```sh
make demo-copper-steps
make demo-synth
```

Copper Steps loops until you press Ctrl-C. The synth demo runs for about 30 seconds. Both open
the guest shell when playback ends.

To start at the guest shell instead, build and boot the standard kernel.

```sh
make build/cons32-desktop build/kernel.c32n build/kernel.o build/system.img
build/cons32-desktop --disk build/system.img --symbols build/kernel.o build/kernel.c32n
```

At the guest prompt, enter `run copper` for Copper Steps or `run synth` for the synth demo.
Enter `run modplay` to choose a four- or eight-channel MOD on the disk. Ctrl-C stops foreground
playback. See the [sound programs guide](examples/sound/README.md) for disk import, background
playback and supported tracker effects.

## Mixed-mode graphics

The display supports 640 × 480 and 1024 × 768 indexed rasters. A separate scene engine renders two
tilemap backgrounds and up to 128 sprites with its own palette. The scene can fill the raster or
appear in a keyed, clipped window at 1× or 2× scale. The legacy 80 × 30 text plane is available
in 640 × 480 mode.

```sh
make demo-graphics
make export-graphics
```

The first command opens the SDL desktop and starts the kernel guest program `/DEMO/GFXDESK`.
At the shell, enter `run gfxdesk` for the same direct-mode demo or `run gfxpanel` for a small
buffered 1024 × 768 panel written in HolyC32. From a shell launch, Q or Ctrl-C returns to the prompt.
The second command writes the indexed desktop capture to `build/graphics-export.ppm` at blank 692.
`make test-gfx-demos` compares it byte for byte with both SDL and the standalone hardware
fixture at the matching animation phase. It also checks the panel's border, fill, glyph and line.

See the [graphics registers and timing](spec/devices/mmio-v5.md), [graphics memory window](spec/bus/memory-v4.md)
and [graphics design](docs/superpowers/specs/2026-11-26-graphics-design.md).

LIBGFX also offers opt-in jobs for preparing a background tile upload or publishing a complete
display bank on a chosen vertical blank. [Runnable graphics use cases](examples/graphics/README.md)

### Copper and Blitter showcase

Run `make demo-copper-blitter` to launch the desktop and start the system disk's `/DEMO/COPBLIT`.
From the CONS-32 shell, enter `run copblit`. Press Q or Ctrl-C to return to the shell.

The display Copper draws the sky gradient and splits the screen at the stage. The scene Copper
scrolls the logo by row. The Blitter fills the rotating vector object on a draw page, which the
guest publishes with an explicit vertical-blank flip.

`make test` checks the showcase pixels, animation and snapshot replay. `make test-desktop` compares
the monitor export with the SDL-presented bytes for the same scene. `make bench-video`
reports exact virtual edge counts and separate host timings for rendering, blitting and composition.
[Copper and Blitter design](docs/superpowers/specs/2026-11-27-copper-blitter-design.md) ·
[Delivery graph and reviews](docs/superpowers/plans/2026-11-27-copper-blitter-delivery.md)

## Packed native instructions and the console

[Native ISA v6](spec/isa/native-v6.md) uses 16-bit instruction slots and even byte PCs. Common
literals, frame slots and relative control transfers fit in one slot. A long instruction carries
a full 32-bit operand. Native assembly uses `.version 6`. Rebuild the kernel and system disk with
the current toolchain to run native code. The monitor reads C32N v6, C32U v3, and snapshots v12 through v16.
The packed ISA retains tagged pairs, device refusals, clock reads and block transfers, and adds the rectangle operations MOVER, FILLR and MOVEK and the stack exchanges XCH and PUT beside a one-clock PICK ([ADR 0033](docs/adr/0033-stack-exchange.md)).

The reset layout sets the data stack to the region from T − 2 MiB to T − 1 MiB and the return
stack to the top MiB of RAM. The pair arena starts empty. A kernel or standalone program can
configure one with `PAIRSET`. [Packed ABI and file formats](spec/abi/packed-native-v6.md) ·
[ADR 0024](docs/adr/0024-packed-native-instructions.md)

`make demo-phase5a` opens the desktop and runs [console.s32](examples/console.s32), an echo program. It polls the input FIFO, shows typed printable ASCII in the text plane, handles Enter and Backspace as LF, CR and BS characters (the desktop sends those keys as characters as well as key events), wraps at column 80 and scrolls at the bottom. To drive it headlessly, start `build/cons32-mcp build/console-echo.c32n` after `make build/console-echo.c32n`, call `console_type` with the text, advance with `run_clocks` (4,096 clocks cover a few characters, while a scroll takes more than 32,768, so the test allows 98,304 per line) and call `console_read` to get the screen as 30 lines of text. [tests/integration/console.sh](tests/integration/console.sh) does this.

## The C and HolyC32 compiler

`cons32cc` compiles C and HolyC32 to packed C32N v6 images and relocatable ELF objects. `make` builds it as `build/cons32cc` with the host C compiler. Its own source is written in the subset it accepts, and `make compiler-selfcheck` (part of `make test`) proves it: `build/cons32cc` compiles every compiler source except `sys_host.c`, plus the stub portability layer `compiler/sys_stub.c`, into `build/cons32cc-self.c32n`. The monitor runs that image, which loads, starts and calls `main`. `main` reaches its first host request and the stub's `abort` halts with TOS `DEADBEEF`.

```text
cons32cc [-HC | -std=c] [-c] [-S | -E] [--check] [--isa=6] [-nostart] [-I dir]... [-o out] file
cons32cc --compile-all [-HC | -std=c] [-c | -S | -E] [--check] [--isa=6] [-nostart] [-I dir]... [-o out] file...
```

| Option | Effect |
| --- | --- |
| `-HC`, `-std=c` | Compile every input as HolyC32 or as C. Without either, `.HC` files are HolyC32 and other files C |
| *(default)* | One file in, one [ELF32 relocatable object](spec/abi/elf-v1.md) out, named from the file's stem plus `.o` in the working directory, without the runtime. More than one input is an error without `--compile-all`. A `-o` ending in `.c32n` draws a warning |
| `--compile-all` | Compile all the inputs as one program with the runtime and write a C32N image. This is the whole-program mode the kernel, the self-compile and the examples use. The image needs it even for one file |
| `-c` | Accepted and ignored per file, even with `-S` or `-E`. With `--compile-all`, write an ELF object of all the inputs instead of an image, without the runtime. A program object (one with `main` or top-level statements) has the entry `__cc_entry`, and a library object has none. Runtime calls stay undefined for the loader |
| `-E` | Write the preprocessed text |
| `-S` | Write native assembly, which `cons32-native asm` turns into the same image |
| `--check` | Parse and check only, writing nothing |
| `--isa=6` | Select the default packed [native ISA v6](spec/isa/native-v6.md) target. |
| `-nostart` | Leave the runtime's `start.c` out. The program defines `_start`, and may define `abort`, `exit` and `abs`. In an object, the file that defines `_start` is the program object, and its `__cc_entry` is `CALL _start; HALT` |
| `-I dir` | Add an include directory, searched before the runtime headers |
| `--ssa`, `--no-ssa` | SSA is the default for host and guest C and HolyC32. Use `--no-ssa` for one translation or `make CONS32CC_SSA=0` for a whole-system opt-out. [Compiler default](docs/adr/0037-default-ssa.md) |
| `--frames` | Keep a frame pointer in every emitted function for backtraces. [Stack-resident locals](spec/abi/c-calling-v1.md#stack-resident-locals) |
| `--frameless-leaves` | Allow eligible private leaves in `--compile-all` native images to omit their physical frames. [Frame rules](spec/abi/c-calling-v1.md#private-frameless-leaves) |
| `--auto-inline` | Select direct calls to visible definitions by body size, use count and loop weight. [Inlining policy](spec/abi/c-calling-v1.md#direct-call-inlining) |
| `--inline-static-leaves` | Inline eligible private integer calls in `--compile-all` native images. [Inlining rules](spec/abi/c-calling-v1.md#inlined-private-calls) |
| `--verify-loop-stacks` | Report loop stack proofs and candidate locals to stderr for `--compile-all` native code generation. Adds diagnostics without changing output. |
| `--no-stack-locals` | Keep every local in its frame slot. By default word locals that are only read and written live on the data stack, reached with `PICK` and `PUT`. [Stack-resident locals](spec/abi/c-calling-v1.md#stack-resident-locals) |
| `--cache-loop-locals` | Keep one initialized integer local on the stack in eligible private loops in `--compile-all` native images. [Loop cache rules](spec/abi/c-calling-v1.md#cached-loop-locals) |
| `-o out` | Name the output. The default is the stem plus `.o` per file, `a.c32n` with `--compile-all`, `a.s32` with `-S` and `a.o` with `--compile-all -c` |

With `--compile-all` the files given form one program, and one program may mix both dialects. Diagnostics are `file:line:col: error: message` on standard error, up to 20 before the compiler stops, and the exit status is 0 on success and 1 on any error.

- **C mode** accepts a freestanding C99 subset with a full preprocessor: no floating point, no `long long`, no VLAs and no compiler extensions. `char` is signed and 1 byte, `short` 2 bytes, and `int`, `long`, pointers and `size_t` 4 bytes. A C file never accepts HolyC32 syntax, and each HolyC32 construct used there gets a message that names it.
- **Kernel builtins** give C the machine operations a kernel needs without new syntax: `__builtin_ei`, `__builtin_di`, `__builtin_setivec`, `__builtin_settvec`, `__builtin_switch_context` and the `__interrupt` function specifier. [C builtins v1](spec/lang/c-builtins-v1.md) pins each one, including the exact task-switch sequence.
- **HolyC32** adds built-in type names such as `U8` and `I32`, `class`, print statements, default arguments, case ranges, calls without parentheses, top-level statements, devices at fixed addresses, interrupt handlers, inline `asm { … }` blocks and tagged-word intrinsics. The [HolyC32 language v1](spec/lang/holyc32-v1.md) pins each one.
- **Calls, frames and memory** follow the [C calling convention v1](spec/abi/c-calling-v1.md). Code and data load at address 0, then BSS and the heap up to `00BFFFFF`. The data stack is at `00E00000`, and frames live on the return stack at `00F00000`.

**The runtime** in `compiler/runtime` is compiled as C into every program. Startup clears BSS, sets up the heap, runs every file's top-level statements in command-line order and then calls `main` if it is defined. The program halts with main's return value, or 0 without a `main`, as TOS. The headers are `stdint.h`, `stddef.h`, `stdbool.h`, `stdarg.h`, `limits.h`, `string.h` (`memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strchr`), `stdlib.h` (`malloc`, `calloc`, `realloc`, `free`, `abort`, `exit`, `abs`) and the platform header `cons32.h`. `abort` halts with TOS `DEADBEEF` and `exit` with its status.

**The console.** `cons32.h` declares every device register as a volatile pointer, and the text console on the 80 × 30 text plane. Startup selects text mode and clears the screen. `Print` writes formatted text there with `%d %u %x %c %s %%`, an optional `-` or `0` flag and a field width. The console handles `\n`, `\r`, `\t` and `\b` and scrolls past the last row.

A C program, [hello.c](tests/compiler/programs/hello.c), prints one line and returns 0:

```c
#include <cons32.h>

int main(void)
{
    Print("Hello, CONS-32!");
    return 0;
}
```

A HolyC32 program, [print_statement.HC](tests/compiler/programs/print_statement.HC), prints with bare string statements and returns 7. It needs no header:

```c
I32 main()
{
    I32 n = 6;

    "Hello, HolyC32!\n";
    "%d * %d = %d\n", n, 7, n * 7;
    "%s-%c %u\n", "abc", 'x', 255;
    "do" "ne\n";
    return 7;
}
```

Compile and run it with the following commands. `--max-clocks N` runs a native image without a trace until it halts or faults. It fails with "Clock budget exhausted" when N clocks pass first. `--text FILE` writes the screen.

```sh
build/cons32cc --compile-all tests/compiler/programs/print_statement.HC -o build/print.c32n
build/cons32-monitor --native build/print.c32n --max-clocks 50000000 --text build/print.txt
```

The monitor reports `Halted` with `TOS=00000007`, and the first four lines of `build/print.txt` are `Hello, HolyC32!`, `6 * 7 = 42`, `abc-x 255` and `done`. The [compiler tests](tests/compiler/run.sh) compile and run every program under `tests/compiler/programs` this way and check diagnostics, `--check` and `-E` output.

### The linker

`ld` merges ELF objects into one program object ([merged objects](spec/abi/elf-v1.md#merged-objects)). `make` builds it as `build/cons32-ld`. Like the compiler, it is written in the compiler's subset behind `compiler/sys.h`, and `make ld-selfcheck` builds it with `cons32cc` and runs the image to its first host request. Every symbol of the output is local except `__cc_entry`, `__cc_heap_pages` and the names given with `--export`, and names that no object defines stay undefined as kernel imports.

`ld` links the C library into each program by default ([the C library](spec/abi/elf-v1.md#the-c-library)): `/SYS/LIB/LIBC.O` on CONS-32, and on the host the file that `--libc FILE` names, such as `build/libc.o`, which `make` builds. `--nostdlib` links none, and leaves the library's names as imports, which the kernel does not export: such a program loads only if it defines every library name it uses. On the host a link needs one of the two. `--library` merges library objects into one library object instead, which is how `build/libc.o` is made. Every program object's `__cc_entry` calls the library's `__cc_libc_init` before `main`. Every program on the system disk links the library, which the disk carries as `/SYS/LIB/LIBC.O`, and the kernel gives programs pages only: `malloc` runs in the program ([task heaps](spec/abi/kernel-v2.md#task-heaps)), so a program that damages its heap ends alone with `abort`.

```sh
build/cons32cc -I compiler/runtime/include tests/ld/fixtures/main.c -o build/main.o
build/cons32cc -I compiler/runtime/include tests/ld/fixtures/count.c -o build/count.o
build/cons32cc -I compiler/runtime/include tests/ld/fixtures/table.c -o build/table.o
build/cons32-ld --libc build/libc.o -o build/linked.o build/main.o build/count.o build/table.o
```

`make test-ld` links multi-file programs this way and runs them through `elflink` against their `--compile-all` builds, and checks the symbol table, deterministic output and the failures. It also links programs with `build/libc.o` and runs them through `elflink` with a stand-in for the kernel calls that the library makes.

### The compiler and the linker on CONS-32

The system disk carries both tools as CONS-32 programs, `/BIN/CC` and `/BIN/LD`. `make` compiles each of their sources on its own with `build/cons32cc`, using `compiler/sys_cons32.c`, which implements `compiler/sys.h` with the kernel's file calls and the console, and links the objects with the C library, `build/cons32-ld --libc build/libc.o`, into `build/programs/CC` and `build/programs/LD`. Each defines `__cc_heap_pages`, the first run of a heap that the C library grows as the program allocates ([task heaps](spec/abi/kernel-v2.md#task-heaps)): 64 pages for CC and for LD, which holds its inputs and output in memory. Measured from 16-page starts while make in `/SRC/CC` built CC, with a sampler task reading `TaskMem` for every task each 50 ms, compiling any of CC's 73 sources took CC's heap to at most 528 pages (2.1 MiB, for most of them), and linking the 73 objects took LD's to 768 pages (3 MiB). CC and LD together fit the page pool of a 16 MiB machine, so they can run at the same time ([page pool](spec/abi/kernel-v2.md#page-pool)). On CONS-32, CC searches `/SYS/INCLUDE`, which holds the runtime's headers and `kernel.h`, after its `-I` directories. In the shell:

```text
/> cd /SRC/T
/SRC/T> run CC hello.c
/SRC/T> run CC -I INC util_with_long_name.HC
/SRC/T> run LD -o HELLO hello.o util_with_long_name.o
/SRC/T> run ./HELLO
```

`make test-kernel-slow` runs these steps in the shell through MCP. Since the MCP disk is read-only, it then runs them again in the monitor with `/BIN/TST/CCBUILD` as the session and checks that the objects and the program that session wrote are byte-identical to the host's.

### make

`make [-f FILE] [TARGET]` reads `MAKEFILE` and rebuilds the out-of-date targets ([make v1](spec/tools/make-v1.md)): rules `target: deps` with tab-indented commands, `NAME = value` with `$(NAME)` and `#` comments. A command is a program and its arguments run directly, without a shell, and a target is rebuilt when it is missing or a dependency's stamp is newer: the FAT v2 change stamp on CONS-32, the modification time on the host. `make` builds it as `build/cons32-make`, in the compiler's subset behind `compiler/sys.h`; `make make-selfcheck` builds it with `cons32cc` and runs the image to its first host request, and `make test-make` runs it on temporary directories. The system disk carries it as `/BIN/MAKE`, built like CC and LD, with a heap request of 32 pages, the most it held in that measurement, and `/SRC/T/MAKEFILE` builds the program above:

```text
/SRC/T> run MAKE
CC hello.c
CC -I INC util_with_long_name.HC
LD -o HELLO hello.o util_with_long_name.o
exit 0
```

On CONS-32 a bare command name is found in `/BIN` and then `/DEMO`, as the shell finds it; on the host it is found in `PATH`.

### Self-hosting

`make test-selfhost` is the self-hosting proof ([ADR 0015](docs/adr/0015-system-utilities.md#the-self-hosting-proof)): CONS-32 rebuilds its compiler from its own disk. `build/selfhost.img` is the system disk plus `/SRC/CC`, which holds every source and header of `/BIN/CC` and a `MAKEFILE` that `tests/selfhost/makefile.sh` generates from the Makefile's list of CC's sources, so the two builds cannot drift. The self-host kernel, `build/kernel-selfhost.c32n` with `kernel/test/selfhost_main.c` as its `KernelMain`, runs `/BIN/MAKE` in `/SRC/CC` and halts with TOS `600D` only when make exits 0. Make compiles each of the 73 sources with `/BIN/CC` and links them with `/BIN/LD`. The test then checks that every object and the linked `/SRC/CC/CC` equal, byte for byte, the host's per-file build in `build/cons32-objs` and `build/programs/CC`. Last, it installs the machine-built compiler as `/BIN/CC` in `build/selfhost-out.img`, boots the ordinary kernel on that disk and compiles, links and runs `/SRC/T/hello.c` with it.

The monitor takes at most 4,294,967,295 clocks in one run, so the test runs the build in chunks of 4,000,000,000 clocks, each restoring the snapshot the one before saved. On the ADR 0016 layout, with CC and LD starting from 64-page heaps, a full run takes 20,151,762,814 clocks, about 21 minutes of machine time at 16,000 clocks per millisecond, in 6 chunks, and make took 818 s (the whole test 832 s, about 14 minutes) of wall time on an Apple-silicon Mac. The test allows 8 chunks, about 1.6 times the measured run. That run time is why `make test-selfhost` is not part of `make test`.

## The kernel

The CONS-32 kernel ([ADR 0011](docs/adr/0011-phase5c-kernel.md), [interface v2](spec/abi/kernel-v2.md) with [v3 page and pair services](spec/abi/kernel-v3.md#page-and-pair-services), [memory layout](docs/adr/0016-memory-layout.md)) is C compiled by `cons32cc` into one relocatable ELF object: each source with `--isa=6 -nostart`, merged by `cons32-ld`. `build/kernel.c32n` is a C32N v6 boot stage (`boot/stage.c`) that carries the object, places it below the stack slots at the top of RAM, relocates it and jumps to it ([the kernel object](spec/abi/elf-v1.md#the-kernel-object)); on a failure it prints `boot: ` and the reason and halts with `TOS=424F4F54`. Every kernel image the Makefile builds is made the same way. The kernel boots, sets up the system heap and the page pool, exports its functions through `JMP` shims in a symbol table, fills the null page at 0, writes the info block at `00001000` that debuggers read, mounts the disk and runs tasks under preemptive priority scheduling. It then boots the session program that `/SYS/BOOT.CFG` names, falling back to `/BIN/SHELL` when the file names none, and supervises it: a session that ends within a second is run again only after a one-second sleep, and after 5 such quick ends supervision stops. A session other than the shell that cannot start for lack of a slot or space is tried 5 times, and then the shell runs instead. The shell is run again whenever it ends. The system disk keeps system programs in `/BIN`, test programs in `/BIN/TST` and demo programs in `/DEMO`; the shell searches `/BIN`, `/DEMO`, and the current directory for bare program names.

The [shell](spec/abi/kernel-v1.md#shell) is a HolyC32 program built from `system/shell`. Its prompt is the current directory, such as `/> `, and `help` lists its commands: `cd`, `cat`, `mkdir`, `rm`, `run PROGRAM [args…] [&]` (the arguments go to the program through `TaskRunWith`, and `&` runs it in the background), `ps`, `kill`, `peek`, `poke` and `sym`. A program the shell runs without `&` gets the keyboard until it ends. To use it on the desktop:

```sh
make build/kernel.c32n build/kernel.o build/system.img build/cons32-desktop
build/cons32-desktop --disk build/system.img --symbols build/kernel.o build/kernel.c32n
```

See [Start the Lisp REPL](#start-the-lisp-repl) to launch Lisp from this shell.

### Guest project workbench

```text
run find -fl /WORK *.HC
run grep -rn RenderScene /WORK
run lines /WORK/VIDEO.HC 15 22
run stat /WORK/VIDEO.HC
run cmp /WORK/BEFORE.O /WORK/AFTER.O
```

`find` walks a directory tree and matches names with `*` and `?`. Its `-l` output includes
file sizes and FAT change stamps, which match the versions returned by MCP `fs.read`.
`grep -rn` searches source trees for literal text and reports absolute paths and line numbers.
`lines` prints a numbered source range, and `stat` shows a path's type, size and version.
`cmp` checks whether two files have identical bytes and reports the first difference.
`run search /WORK RenderScene` adds a file version to each source match. Pass its next offset
to get the following page.
These commands work with any project on the guest disk. [Command reference](spec/tools/workbench-v1.md)

### File tools

The file tools ([ADR 0015](docs/adr/0015-system-utilities.md#utilities-in-build-order)) are programs in `/BIN`, one HolyC32 source each in `system/tools` that includes the shared helpers of `system/tools/tool.HC` and `path.HC`. The tools and the shell share their error texts in `system/include/error_text.HC`. Run them with `run NAME args`, or from any session with `TaskRunWith`. Each exits 0 on success and 1 on any error, prints a failed call as the shell does, `error: cannot VERB 'PATH': TEXT`, and prints `usage: NAME ARGS` for wrong arguments. Options come before operands, and `--` ends them.

| Tool | Action |
| --- | --- |
| `ls [-1Clt] [PATH...]` | Lists directories first, then files, in name order (or newest first with `-t`). On the console the names go in columns, with a `/` after a directory's; into a pipe or a file, one per line (`-1` forces one per line, `-C` columns). With `-l`, one line per entry: `d` or `-`, the size (bytes, then `K` or `M`), the FAT v2 change stamp and the name. A file PATH lists that file alone, and with more than one PATH each directory's listing follows a `PATH:` line. `ls` is not a shell built-in; it runs `/BIN/LS` |
| `cp SRC DST` | Copies a file, into DST/basename(SRC) when DST is a directory. It refuses a directory SRC and a DST that names SRC in any case, and reads the whole source before it writes |
| `mv SRC DST` | Renames or moves with `FileRename`, into DST/basename(SRC) when DST is a directory. A DST that names SRC in the same case is refused, and in another case only the case changes |
| `rm [-r] PATH...` | Removes files and empty directories, with `-r` a directory's contents first, depth first. It goes on past a PATH that fails and exits 1 if any did. It refuses the root and a last name of `.` or `..` |
| `mkdir [-p] PATH...` | Makes directories, with `-p` the missing ones on the way too, and an existing directory is then no error |

`make test-tools`, part of `make test`, runs them from the shell through MCP on a copy of the system disk, with a 40-byte mixed-case name and a 2 MiB file.

`help [NAME]` prints `/SYS/HELP/NAME.TXT`, or `INDEX.TXT` without a NAME, and `error: no help for 'NAME'` for a missing page. `system/help` holds one page for each program in `/BIN`, `SHELL` for its built-in commands too, with the usage line first and lines of at most 78 columns, and the system disk carries them as `/SYS/HELP`. `make test-tools-help`, part of `make test`, lists `/BIN` and fails for a program without a page.

**Virtual consoles.** Every task writes and reads a console, a grid of up to 128 × 64 text cells with its own cursor and a 256-event input queue ([ADR 0027](docs/adr/0027-virtual-consoles.md), [kernel ABI v5](spec/abi/kernel-v5.md)). The kernel, the shell and the programs it runs share the 80 × 30 system console, console 1, so the text screen looks as it always has. The screen shows one console, and keys go to it. `ConCreate` makes another console, whose grid takes up to 4 pages of the page pool, owned by the calling task and freed when that task ends. `ConChildren` starts later tasks on it, `ConCells` and `ConChanged` read it back, `ConPush` queues input on it, `ConShow` puts it on the screen and `ConPointer` lets it receive pointer events. Ctrl+Alt+F1 always brings back the system console, and Ctrl+Alt+F2 to F9 show consoles 2 to 9; over a graphics program they switch the screen to text mode, and Ctrl+Alt+F12 gives the program its display back ([console switching](spec/abi/kernel-v6.md#console-switching), `make test-console-switch`). `make test-vcon`, part of `make test`, drives these calls from the shell through MCP.

The test kernel and the tests:

```sh
make build/kernel.c32n build/kernel-test.c32n
build/cons32-monitor --native build/kernel-test.c32n --max-clocks 50000000 --text build/kernel.txt
make test-kernel
```

The console reports the native ISA, installed RAM and kernel ELF size before handing control to
the kernel. It then reports allocator sizes, kernel exports and debugger setup, disk mount,
scheduler startup, workspace availability and the selected session. The banner shows the kernel
release and build number, for example `CONS-32 kernel 0.1.0+42`. At the shell, `ver` reports both
the running kernel and the shell as `major.minor.patch+build`. The build number defaults to the
first-parent Git commit count, or zero in a source archive. Override both builds with
`make BUILD_NUMBER=42 build/kernel.c32n build/system.img`.
The kernel info block still reports ABI version 2. Boot loads palette entries 0–15 with the standard 16-colour text palette, so text is light gray (`AAAAAA`) on black rather than the RGB332 boot palette's blue. The test kernel, built with `kernel/test` in place of `kernel/main.c`, prints `PASS` or `FAIL` and a name for each unit test and halts with `TOS=0000600D` when all of them pass, or `BAD` otherwise. A kernel panic prints `PANIC:` and a message and halts with `TOS=50414E43`. `make test-kernel`, part of `make test`, also boots the real kernel in `cons32-mcp` and checks the banner, the info block and the first shim, and then drives the shell with `console_type` and `console_read`: every command, its errors, typing to a program the shell runs, a full input buffer and a restart of the shell. Last, it debugs through MCP as an agent would: it runs `BADPTR`, reads the crash with `crash_report`, resolves its backtrace with `symbol_lookup`, checks `task_list` against `ps` and patches `PATCHME`'s data with `memory_write` while it waits for a key. `task_list`, `symbol_lookup` and the crash part of `crash_report` read only the info block and the records it points to, and refuse a block with the wrong magic or version or records that leave RAM.

Type a program name or path directly at the guest shell. A bare name searches `/BIN`, `/DEMO`,
then the current directory. Commands such as `ls -l`, `mkdir -p` and `help hexdump` select the
packaged utilities directly. Use `|` to stream text through up to eight foreground commands, for
example `cat "Build Notes.TXT" | grep 'needs review'`. Single and double quotes keep spaces and
operators in the same argument. Use `""` for an empty argument, or `\|` and `\&` for literal
operators outside quotes. Direct commands and pipelines print nonzero exit codes. `run` also
prints the exit code on success.

Command lines wrap and hold up to 512 characters. Use Left and Right to move, Home and End
to jump, and Backspace or Delete to erase. Up and Down browse the last 32 commands from this
shell session. Moving down past the newest entry restores the draft and its cursor position.

Use `> FILE` to replace a file with command or pipeline output, or `>> FILE` to append.
For example, `cat NOTES.TXT | grep todo > /WORK/TODO.LOG` saves the matches, and
`ver >> /WORK/TODO.LOG` adds the version lines. Quote a destination name that contains spaces.

At the guest shell, `mem` shows installed RAM, page-pool usage, the largest free run, code pages
and the system heap. `hexdump /WORK/MAIN.O` recognizes the CONS-32 ELF object and prompts for
sections, symbols, relocations, or all three. Press Space or Enter to continue through the report.
Use `hexdump symbols /WORK/MAIN.O` for a noninteractive page. `sections` and `relocations`
also work as operations, and `--from INDEX` continues a table. Use `-r`, `-s OFFSET` or `-n COUNT`
to inspect raw bytes.

## The debugger

The desktop has a debugger in a second window ([ADR 0014](docs/adr/0014-host-debugger.md)). Press F12 to open or close it. `--debug` opens it at start, paused before the first instruction:

```sh
make build/kernel.c32n build/kernel.o build/system.img build/cons32-desktop
build/cons32-desktop --debug --disk build/system.img --symbols build/kernel.o build/kernel.c32n
```

Right-click a disassembly row and choose **Symbol details**. The details show the symbol and
offset, target and shim addresses, and the original ELF symbol and section offset when the matching
kernel object is loaded. `sym` follows the PC, `sym ADDR` pins an address, and `sym off` hides the details.

`--symbols build/kernel.o` gives the debugger the kernel object's symbol table, so it names every kernel function and static object, not only the exports. Without it, code the kernel does not export is shown as the nearest export below it, such as `TaskArgv+84`, or as no symbol when none lies below it. The object's statics, named `__S<id>_name` in it, are shown as `name`, and either form finds them. Functions and objects of `.text`, `.data` and `.bss` count, local or global; section symbols and the compiler's unnamed literals (`__D<id>`) do not. They are placed as the boot stage placed the kernel, from `__kernel_start` in info block v2, and are used only when the object is the running kernel's: its size must match the kernel's region, and every export the kernel gives in that region must start one of the object's functions. An object from another build, such as a `build/kernel.o` newer than a restored snapshot, places nothing, and the host says so once on stderr, so names come from the exports alone rather than being wrong. A file that is not an ELF v1 object is a usage error.

The window shows six panes (Disassembly, CPU, Memory, Stacks, Tasks and I/O) above three lines. The command row holds the command line, or the last result, and the `Run`, `Pause`, `Step`, `Over` and `To` buttons at its right end. Below it, a line says what the mouse does, and the who line shows the run state, clock, task, PC and frame rate. The rate shows `-` until it has been measured.

The I/O pane shows the interrupt controller, both timers, the input FIFO, the disk controller,
both mailbox slots, video and sound. The video rows include Copper list selections and faults,
buffering, front pages, pending flips and the Blitter countdown. Sound masks are hexadecimal with one bit
per sample channel or synth voice, starting with bit 0. The sequencer rows show each channel's state, list position, fetched command words and wait
condition. The pane samples the current device state without advancing clocks or consuming
queued input or mail. Use the mouse wheel over the pane to see hidden rows.

Native breakpoints follow CPU opcode dispatch. The sequencer has passive list and physical-latch
inspection through the I/O pane, `--sequencer-state` in the monitor and `sequencer_state` in MCP.
Legacy bus traces report CPU presentations only. Host RAM edits overlapping the list, descriptor
or data range of an active channel are rejected in full.

With the debug window focused, F5 runs or continues, Shift+F5 pauses, F10 steps over and F11 steps one native instruction. Holding F10 does not start a new step over while one is still running. Other typing goes to the command line, whose commands are `run`, `pause`, `step [n]`, `over`, `go ADDR`, `break ADDR`, `clear ADDR`, `mem ADDR`, `dis ADDR` and `help [2]`. ADDR is hex when it is valid hex, with an optional `0x`, so `ADD` is a number. Any other ADDR is a kernel symbol name, and `@name` always means a symbol, so `@ADD` finds a function called `ADD`. Each button runs the command of the same name. `To` runs to the selected disassembly line, or says `select a line first`.

On a disassembly line the left button selects the line, marked `>`, and toggles a breakpoint. The middle button runs to the line, and the right button selects it and opens a menu. On a memory or stack word the middle button follows the word's value: the Memory pane opens at the address the word holds. While the debug window has focus, no key reaches the guest, and keys held in the game window are released for the guest when the focus leaves it.

When a breakpoint is hit, a step over or run to arrives, a trap is delivered in a stepped-over call, or the machine halts or faults, the command row says so. On a high-DPI display the window is drawn at a whole number of device pixels per point, with the font sharp at 1:1 in points.

While the debugger is paused, the machine advances no clocks, the sound stops and the game window keeps its last frame. A breakpoint, a finished step over or run to, a halt or a fault pauses it. Closing the window lets the machine run on without breakpoints, as it does without the debugger, and the breakpoints come back when it opens again. Opening, pausing, stepping and continuing never change what the program computes. The debugger is not available with `--once`, which rejects `--debug`, and F12 is then an ordinary key.

## Profile native execution

To find where the guest spends its time, start the desktop with `--hotspots FILE`.
The desktop writes the cumulative report when you pause in the debugger and when
you close the emulator. You can open the report alongside the debugger. Provide
the matching kernel object to see private functions such as the scheduler.

```sh
build/cons32-desktop --hotspots build/hotspots.txt --symbols build/kernel.o --disk build/system.img build/kernel.c32n
```

The monitor accepts the same flags. For a repeatable measurement window, boot
the kernel once, save a snapshot, then profile a fixed number of guest vblanks.

```sh
build/cons32-monitor --native build/kernel.c32n --disk build/system.img --disk-volatile --vblanks 180 --save build/shell.c32s
build/cons32-monitor --restore build/shell.c32s --vblanks 600 --symbols build/kernel.o --hotspots build/shell-hotspots.txt
```

The sampler picks one pseudorandom edge in every 16,000 emulated clocks using a
repeatable seed. Debugger pauses add no samples while the guest clock is stopped.
The report counts parked `WAITIRQ` and time before the first native dispatch
separately. All other samples use the last admitted native instruction address,
including stalls and interrupt entry until the next dispatch. The top 24 rows
show each hotspot's estimated percentage of all clocks and of active clocks.
Matching kernel text addresses are grouped by function. Other code appears by
address because a guest program can exit and its memory can be reused.

Collection and reporting fit within 1 MiB of host profile storage. After 32,768
active samples a uniform reservoir keeps representing the entire run, including
later activity. The sample totals and parked count continue accumulating.
Profiler state stays in the host and starts fresh on restore.

Use `--profile FILE` to export a JSON histogram of native instructions. A profile without an
explicit budget runs untraced until halt, fault, or the default 4,294,967,295-edge budget.
Use `--max-clocks N`, `--clocks N` or `--vblanks N` to choose a different endpoint.

```sh
make build/cons32-monitor build/profile-fib.c32n
build/cons32-monitor --native build/profile-fib.c32n --profile build/fib-profile.json
make bench-native-profile
```

The benchmark target writes four verified workload profiles under `build/native-profile/`.
`--profile` and the benchmark use the exact profile described below.

Headless and attached MCP sessions expose `profile_start`, `profile_read`, and `profile_stop`.
Start at the current clock, advance the machine normally, then stop to freeze the profile.
Stop before reading multiple pages to get totals from the same edge. A reset, successful image
replacement, or restore clears the host profile. Saving a machine snapshot leaves the profile
active.

By default `profile_start` takes a sampled profile: every 1,000 edges it records the native IR
address. `{"period": N}` samples every N edges, 1 to 1,000,000. The samples are taken inside the
batched run loop, so the machine keeps nearly its full speed, and every edge counts toward the
next sample, whether the machine runs, waits for an interrupt or single-steps. The version 2
report has `mode` `"sampled"`, `period`, `samples`, and `functions`, most samples first. Where
the kernel view names an address (with `--symbols` for the kernel's own functions, as
`symbol_lookup` does), its samples are grouped under the function's `symbol` and start `address`,
with the count of distinct sampled `addresses`. Other addresses have a null `symbol` and a row
each. Reads and stops take an optional `from` row cursor and return 20 rows; continue with `next`
until it is null.

`{"mode": "exact"}` starts the exact version 1 profile. It runs every edge through the host and
costs about a third of emulator speed. For its reads and stops, `from_opcode` is an optional
inclusive cursor from 0 to 255. Continue reading with the returned `next_opcode` until it is 256.
The report counts successful dispatches and attributes each complete interval to the
opcode dispatched at its beginning. This includes any intervening fetch, spill, fill, or
interrupt work. Each opcode row has `dispatches`, `completed_intervals`, and `clocks`. The
`leading_clocks` before the first observed dispatch and `trailing_clocks` after the last one
remain separate from `attributed_clocks`. For the mean clocks per completed interval, divide
`attributed_clocks` by the sum of `completed_intervals`.
[Native density benchmarks and implementation plan](docs/superpowers/plans/2026-11-28-native-density.md)

## Pause and resume

An explicit clock budget lets the monitor stop and save between any two edges. This example stops in `Bus_Wait` with a pending write after 5 clocks and resumes it in a new process.

```sh
build/cons32-monitor --clocks 5 --save build/pending.c32s build/memory-demo.c32u
build/cons32-monitor --restore build/pending.c32s
```

Use `--rom FILE` when starting a new machine to load up to 128 KiB of raw ROM bytes. The monitor, the desktop and MCP take `--ram-mib N` for a RAM of N MiB, from 16 (the default) to 256, which the guest reads from `RAM_SIZE` at `F005D000`. The [memory map](spec/bus/memory-v5.md) defines addresses and wait states. The [snapshot specification](spec/snapshots/format-v16.md) covers the CPU block, validation and the devices. A snapshot restores only into a machine with the same RAM size. Earlier versions are rejected.

The monitor, the desktop and MCP take the same graphics options. `--graphics v1` is the default. `--graphics v2` creates a [Graphics V2](docs/adr/0038-graphics-v2-contract.md) machine and accepts four optional sizes, which default to the guaranteed minimums: `--tram-input-kib` (64 to 1024), `--tram-map-kib` (16 to 256), `--tram-output-kib` (32 to 256) and `--vram-mib` (16 to 256), each a power of two. A size option without `--graphics v2`, a repeated option or an out-of-range size is a usage error that names the option, and nothing is allocated. `cons32-monitor --restore FILE` without `--graphics` creates the machine the file was saved from; with `--graphics` it creates what was asked and the restore refuses a file of another configuration. `cons32-mcp --attach SOCKET` takes no graphics option, because the desktop owns the machine. The desktop, the monitor's frame export, MCP `frame_read` and the debugger show a V2 machine's published picture through the same compositor as V1. The monitor's `Video:` line on V2 reads `Video: frames=N started=N published=N frame_cost=N commit_refusals=N upload_refusals=N`. On a V2 machine `--gfx-timeline FILE` writes the modelled frame timeline of the active command set as CSV (one row per event, in edges from the frame's start, after the run), and `--gfx-timeline-event N` with `--gfx-timeline-detail FILE` writes the spans inside event N in quarter edges. They change nothing in the run, a V1 machine or an event outside the list is an error that names the option, and the times are the cost model's, modelled and not physical.

The debug path shows what [ABI v22](spec/abi/c-odin-v22.md) defines and no more: the sixteen frame-state words, the readable registers, and the bus signals `contract`, `refresh_age`, `refresh_edges` and `refresh_stall_edges`. The emulator has no stall counter, stalled time, VRAM latency or scanout underflow, and no host prints a placeholder for one. These are properties of the FPGA's memory system, which the software implementation does not model (ruling A5 of ABI v22, ADR 0038 section 6 item 7), so only the FPGA reports them.

## Connect an MCP client

### Work with guest files

Use `cd /HOME` in the guest shell for personal files. Use `/WORK` for files you want to exchange
with an MCP client. The system image includes both directories and the kernel creates either
directory if it is missing on an older mounted image.

| Tool | Arguments and effect |
| --- | --- |
| `fs.list` | `{"path":"/WORK"}` returns names, sizes, versions and directory flags. Pass a nonzero `nextOffset` as `offset` to get the next page. |
| `fs.stat` | `{"path":"/WORK/MAIN.HC"}` returns the type, byte size, and version without downloading the file. |
| `fs.mkdir` | `{"path":"/WORK/SRC"}` creates one directory whose parent exists. It reports `created`, the directory's version and checkpoint status. Repeating the call keeps the existing version. |
| `fs.read` | `{"path":"/WORK/MAIN.HC"}` returns up to 2,048 decoded bytes as `contentBase64`, plus the file's `version`, `size`, `nextOffset` and `eof`. Pass that version as `ifVersion` with later chunks to detect changes during a download. |
| `fs.write` | `{"path":"/WORK/MAIN.HC","contentBase64":"Cg==","ifVersion":0}` creates a new file. To replace an existing file, use its current `version` as `ifVersion`. An omitted version also means create. |

Send at most 8 KiB of decoded data per write call and 256 KiB per file upload. To send several
chunks, start with `final:false`, then use the returned `uploadId` and `nextOffset` in each
subsequent call with the same path and version. Set `final:true` on the last chunk. A new upload
replaces the current staged upload. The guest publishes the file only after the final call
succeeds. A write returns its new version and checkpoint status. `Saved` means the image was
checkpointed, and `Volatile` identifies a disposable session. With `Busy` or `Failed`, the
guest wrote the file and the host checkpoint remains pending or failed.

Both headless and attached MCP use the running guest filesystem. Resume a paused desktop
before using these tools. [Guest workspace ABI](spec/abi/workspace-v1.md)

### Check writable disk persistence

The guest disk is writable. `--disk FILE` saves to that image by default. `--disk-out FILE`
saves to a separate image, and `--disk-volatile` keeps changes only for the running session.
MCP `disk.status` reports `persistent`, `pending`, `outputPublished`, `filesystemBusy`, and
`workspaceVersion` (zero until the workspace is ready). `disk.checkpoint` requests an immediate
save to the configured image and returns `Saved`, `Volatile`, `Busy`, or `Failed`. Both disk
tools also work with a paused desktop. A checkpoint publishes complete guest filesystem changes
and refuses to overwrite an image changed outside the session.

### Run guest programs from MCP

`guest.run` launches a guest task and waits for its exit. `path` is an absolute guest file path.
Use `args` for a list of arguments and `cwd` to set the guest working directory, which defaults
to `/WORK`. For example, `{"path":"/BIN/LINES","args":["MAIN.HC","10","20"]}` shows a source
range, and `{"path":"/WORK/APP.LSP","args":["two words"]}` runs a Lisp program through the
native compiler and cache.

The result includes `output`, `exitCode`, `truncated`, `timedOut`, and `checkpoint`. Output is
the first 2,048 console bytes converted to UTF-8. The task gets a private console without
interactive input. `timeoutMs` defaults to 30,000 guest milliseconds and accepts 1 to 60,000.
A nonzero exit code is a program result. A launch failure is an MCP tool error. The tool works
headless and with a running desktop attachment. [Guest workspace ABI](spec/abi/workspace-v1.md#run-a-guest-program)

Set `logPath` to save up to 256 KiB of console output to a guest file under `/WORK`. The result
still includes the short inline preview and a `log` receipt with the file version, captured size,
truncation and write status. The log keeps raw CP437 console bytes. Pass `ifLogVersion` to replace
the exact version you read. The default creates a new file.

`fs.search` returns matching paths, line numbers, text previews and file versions. Send the
returned `nextOffset` as `offset` to continue. `elf.inspect` returns a page of `sections`,
`symbols`, or `relocations`. Send its `version` as `ifVersion` on subsequent pages to detect a
changed object. Both tools run the same guest utilities available from the shell.

### Control the open desktop

On macOS and Linux, start the desktop with a private Unix socket and give Codex the same absolute
socket path. From the repository root, build both executables and register `cons32-live` once.

```sh
make build/cons32-desktop build/cons32-mcp build/kernel.c32n build/system.img
mkdir -m 700 -p "$HOME/.cons32-live"
codex mcp add cons32-live -- "$PWD/build/cons32-mcp" --attach "$HOME/.cons32-live/desktop.sock"
```

To open a desktop that Codex can control, run:

```sh
mkdir -p "$HOME/.cons32"
test -e "$HOME/.cons32/work.img" || cp build/system.img "$HOME/.cons32/work.img"
build/cons32-desktop --listen "$HOME/.cons32-live/desktop.sock" --disk "$HOME/.cons32/work.img" build/kernel.c32n
```

After registering the server, reload MCP servers in Codex or restart the Codex app. With the
CONS-32 shell visible, ask Codex “Run `ls` in the live CONS-32 window.”
You can take turns at the keyboard and use F12 to show the shared debugger. Its breakpoints and
run state stay active when you hide it. The bridge can discover tools with the desktop closed
and reconnects on the next request after you reopen the desktop. The desktop removes the socket
on clean exit. After a forced exit, use a new socket path or remove the stale socket once you have
confirmed the original desktop is gone.

Live MCP exposes `console_read`, `console_type`, `cpu_inspect`, `video_inspect`, `gfx_timeline`, `gfx_timeline_detail`, `glyph_read`, `task_list`, `symbol_lookup`,
`crash_report`, `memory_read`, `stack_read`, `breakpoint_set`, `breakpoint_clear`,
`machine_status`, `machine_pause`, `machine_resume`, and `step_native`. The desktop advances
clocks automatically while running. If paused, `console_type` queues characters for when it
resumes. `step_native` advances to the next native dispatch edge and leaves the desktop paused.
See [the attach decision record](docs/adr/0019-desktop-attach.md).

### Start a headless machine

Configure the client to launch the absolute path to `build/cons32-mcp` as a stdio server. Each process owns a fresh machine. Optionally pass a `PROGRAM.c32u` or `PROGRAM.c32n` path at launch, and `--disk FILE` to load a disk image as the monitor does, and `--ram-mib N` to set the RAM size, and `--graphics v2` (with its size options, see the memory section above) for a Graphics V2 machine. With `--symbols build/kernel.o`, the kernel-aware tools also know the kernel's functions and objects that it does not export, as the [debugger](#the-debugger) does. A mounted disk saves in place by default. `--disk-out FILE` chooses a separate destination
and `--disk-volatile` makes the session disposable. It implements the MCP `2025-11-25` handshake, `ping`, `tools/list` and `tools/call`. Clocks and retirement counts refer to the microarchitecture. With a native image, `state.native` reports the next PC, data SP, return SP and the on-chip TOS (see `buffered`; 0 when nothing is on chip, whereas the monitor summary falls back to RAM), and A3 holds the heap cursor.

| Tool | Arguments and effect |
| --- | --- |
| `machine_reset` | No arguments. Restore the built-in boot microprogram and reset the volatile devices. RAM, ROM, the disk medium and sample RAM are preserved. |
| `cpu_inspect` | No arguments. Inspect CPU state, including the first 16 words of both scratchpads, the native registers and stack state, the last dispatch index, return depth and the pending bus request. `native` also reports `fault_address` and `ir_address`, the address of the opcode the last native dispatch consumed. `native.ie` is the interrupt enable bit, as a boolean. `bus` also reports `contract` (8 on a V1 machine, 9 on V2) and the memory refresh state: `refresh_age`, `refresh_edges` and `refresh_stall_edges`. `trap_frame` and `trap_handler` are the trap registers A18 and A19. `trap` decodes the 13-word trap frame while a trap is delivered (A18 not zero and STATUS 1). |
| `run_clocks` | `{"clocks": 1}` for one edge. Accepts 1–4,096 clocks and stops early on halt or fault. |
| `step_microinstruction` | No arguments. Complete the current microinstruction through retirement, halt or fault. A microinstruction whose access waits on a Blitter operand lock runs on until the edge after the blit retires, which can take up to 1,579,040 clocks (2,365,472 for a copy in a [v11 logic mode](spec/devices/mmio-v11.md#logic-modes)). |
| `input_push` | `{"word": 16842756}` queues a key-down event for scancode 4. |
| `mailbox_send` | `{"word": 42}` submits one host-to-guest word. Reports full slots as tool errors. |
| `mailbox_receive` | No arguments. Returns `present` and `word` and consumes the guest-to-host slot when present. |
| `scratch_read` | `{"bank": "A", "start": 0, "count": 4}` reads 1–64 words of scratchpad A (256 words) or M (16 words). Out-of-range requests are tool errors. |
| `console_type` | `{"text": "Hi ☺"}` queues one type 7 character event per character, carrying its Unicode code point unchanged. It is a tool error, and nothing is queued, when the text needs more slots than the 32-event input FIFO has free. |
| `console_read` | Returns `{"lines": [30 strings], "cursor": {"x": 0, "y": 0}}`: the 80 × 30 text screen as UTF-8 with trailing blanks trimmed, and the cursor register. The text copy of the result is replaced by a short note when the screen is too large to carry twice under the 64 KiB reply cap. |
| `memory_read` | `{"address": 8192, "count": 4, "width": 4}` reads 1–256 words (width 4, the default) or bytes (width 1) of RAM, `00000000–00FFFFFF`. The device range is refused because reading it has side effects. A word access needs a 4-byte aligned address. A rejected request is a tool error. |
| `memory_write` | `{"address": 8192, "values": [1, 2], "width": 4}` writes 1–256 words or bytes to RAM under the same rules. It validates the whole range first and changes nothing on rejection. |
| `step_native` | No arguments. Run until the CPU consumes one more native opcode, halts or faults, at most 1,000,000 clocks. The instruction is dispatched and its microcode has not yet run. A Blitter lock wait longer than the cap ends the step early, still waiting. |
| `breakpoint_set`, `breakpoint_clear` | `{"address": 16}` sets or clears a breakpoint at a even address and lists the breakpoints left. At most 16. A breakpoint hits when a native dispatch consumes an opcode at that address, never on an operand slot. Breakpoints are checked inside the batched run loop, so they cost little speed. |
| `run_until` | `{"clocks": 1000000}` runs 1–50,000,000 clocks, or until a breakpoint, halt or fault. `stop` is `Breakpoint`, `Halted`, `Faulted` or `Budget`. |
| `stack_read` | `{"kind": "data", "max": 16}` reads the data stack from the top, on-chip entries first and then RAM up to DS_BASE, at most 256. `{"kind": "frames"}` walks the frame chain from FP (`fp` and `return_address`), at most 64, and so misses the caller of a function without a frame ([ADR 0034](docs/adr/0034-stack-resident-locals.md)). `{"kind": "calls"}` scans the return stack instead and lists every return address that follows a `CALL`, with `fp` 0 where there is no frame. |
| `sound_inspect` | Reads sound globals and the eight channel and voice register sets without advancing clocks. |
| `video_inspect` | No arguments. Reads raster dimensions, scene counters, `device` (1 or 2) and, on a V2 machine, a `v2` object with the frame, commit, upload and refusal state, Copper list selections and faults, buffer pages and flip counts, and Blitter status and timing without advancing clocks. |
| `sequencer_state` | No arguments. Reads the four channels at one machine boundary and returns their command, wait, progress and physical-latch state. Available over headless MCP and live desktop attach. |
| `glyph_read` | `{"x": 2, "y": 3, "w": 5, "h": 1}` reads a rectangle inside the 128 × 96 glyph map of [peripherals v10](spec/devices/mmio-v10.md) without advancing clocks. `lines` holds one UTF-8 string per row: glyph numbers 0–255 map through code page 437 as in `console_read`, higher numbers show as U+FFFD, and trailing glyphs 0 and 32 are trimmed. `cells` holds the raw 32-bit cell words, one array per row. `control`, `font` and `origin` are the working glyph registers, and `display` the copies latched at the last vertical blank. A rectangle whose reply exceeds the 64 KiB cap is a tool error. The whole map fits only while it is mostly empty: real cell words take up to 10 digits each, so a full map of them is over the cap. |
| `sound_measure` | `{"clocks": 441000}` advances 1–100,000,000 clocks, stopping early on halt or fault. Returns generated frame count, peak and integer RMS per side, and non-silent frame count. Discards audio queued before the call. |
| `crash_report` | No arguments. `cpu` gives the phase, fault, clocks, native PC, next PC and fault-address latch, and `stopped` is true after a halt or fault. `delivery_in_progress` is true, with the frame in `trap`, while the trap frame's STATUS is 1: inside the kernel's handler, or after a halt during delivery such as a double fault or a bus error on the spill. With a kernel info block at `00001000` ([kernel interface v2](spec/abi/kernel-v2.md)), or at `003FFF00` for a v1 kernel in an older snapshot, `crash` is the kernel's last crash record, if any: the task, reason, PC, fault address, stack registers and backtrace, the PC and each return address resolved to `name+offset` as it was at the crash. Shims and kernel functions resolve as in `symbol_lookup`. An address where programs' code lies, the page pool (the code area of v1), is named only after the crashed program, measured from its entry, while its task entry is still free with the record's name and no other export or live task starts between that entry and the address. A program loaded since into the freed block does not take the name. Otherwise the symbol is `""`, never a guess. Without one, `kernel` is false and `kernel_error` says why. |
| `task_list` | No arguments. The live tasks of the kernel's task table in id order: `id`, `state`, `priority` and `name` as the shell's `ps` shows them, heap `pages` and `entry` address, with the `current` task id and the tick count. |
| `symbol_lookup` | `{"name": "Print"}` returns the symbol's `shim` and `target`, and `withdrawn`, which is true, with target 0, for a withdrawn symbol. A name that only the `--symbols` object has gives shim 0 and its address as `target`. `{"address": 8260}` returns where the address belongs as `symbol` (`name+offset`, decimal offset) and its `kind`: `Shim` for a used shim, `Function` for an exported function at or below it in the kernel image or the page pool, `Kernel` for a function or object of the `--symbols` object at or below it in the kernel's text, data or BSS, which wins over a lower export but not over one at the same address, or `Program` for the code of a live task or of the crashed program, named by the task and measured from its entry address, so a crashed program's code still resolves after its exports were withdrawn. A tie goes to the export, then the live task, so a lookup shows what a block holds now. The crashed program counts only while its task entry is free and keeps the crash record's name. |
| `console_list` | No arguments. The consoles of the kernel's [console record](spec/abi/kernel-v6.md#the-console-record), found through info-block word 18, in id order: `id`, `kind` (`text` or `pixel`), `owner` (-1 for none), `w`, `h`, `cursor_x`, `cursor_y`, `changes`, `shown`, and `surface_w` and `surface_h`, a pixel console's surface in pixels (0 for text). The cursor and `changes` are read from the kernel's console object through the addresses the entry gives, so they are current. It is a tool error without a kernel-v6 record, or when the machine stopped while the kernel wrote an entry: run a few clocks and retry. |
| `console_cells` | `{"id": 2}` reads text console 2's grid as `{"w", "h", "lines"}`, its rows in console order from the ring's top, CP437 mapped and trailing blanks trimmed as in `console_read`. `console_read` still reads text RAM, the shown console. A full 128 × 64 grid fits the 64 KiB reply cap. |
| `console_send` | `{"id": 3, "text": "q"}` or `{"id": 3, "events": [117440625]}` pushes one type 7 character event per character, or the event words given, into console 3 through the record's request slot, 16 to a request, with `ConPush`'s rules. For each request it runs clocks in steps until the kernel's timer tick takes it, at most `clocks` (1–50,000,000, default 2,000,000). Returns `{"pushed": n}`: it stops at the first request the console took only part of, as with a full queue or no foreground task. A free id, a request the kernel did not finish in time, or a halt, fault or breakpoint first is a tool error. A request cut short that way stays pending and may be partly pushed: the kernel finishes it as the machine runs, 4 events a timer tick, and `console_send` refuses another until then. |
| `frame_read` | `{"x": 320, "y": 300, "w": 4, "h": 4}` reads up to 64 × 64 pixels of what the screen shows, the RGB that `cons32_video_compose` makes of the raster, regions, scene and glyph plane, as frame export does, as `rows` of lowercase hex, 6 digits a pixel. `"layer": "raster"` reads the displayed raster page's palette indices instead, 2 digits a pixel. It never advances clocks. The rectangle must lie inside the current frame. A full 64 × 64 of RGB, about 25 KiB, fits the reply cap. |
| `gfx_timeline` | Graphics V2 only. `{"set": "active", "first": 0, "count": 256}`, all optional (`set` is `active`, `pending` or `working`), replies `{"summary": {...}, "first": n, "events": [...]}`: the modelled frame timeline, one event per decoded command plus the frame base and the memory term, with `start` and `duration` in edges from the frame's start, `kind`, `index`, `opcode`, `header`, `band` (omitted outside a band), `bytes` and `spans`. A reply holds at most 256 events, so a long list takes several calls; `cons32-monitor --gfx-timeline` writes the whole list. These are modelled costs, not physical time. Reads state only and never advances clocks. |
| `gfx_timeline_detail` | Graphics V2 only. `{"event": 1, "set": "active", "first": 0, "count": 512}` replies `{"total": n, "first": n, "spans": [{"start_q", "duration_q", "kind", "row", "group"}]}`: the spans inside one event in quarter edges, at most 512 a reply. Modelled, not physical. |

Run and step report the clocks and microinstructions retired by that call, alongside the resulting CPU state. Frames are newline-delimited JSON-RPC. The server accepts up to 16 KiB per frame, 32 nested JSON containers and 128 UTF-8 bytes per string request ID. Protocol replies are capped at 64 KiB. When `tools/list` returns a `nextCursor`, pass it back as `params.cursor` for more tools. Clients can inspect the machine after a rejected request or a stopped run without advancing it. [MCP stdio specification](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports)

To try the exchange directly after building, run:

```sh
build/cons32-mcp <<'EOF'
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"shell","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/list"}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"step_microinstruction"}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}
EOF
```

## Disk images

The disk exposes a single 512-byte sector buffer. A scheduled file call sleeps while its
medium is busy. Disk IRQ 3 wakes the caller, and an aligned read copies the ready buffer
with native `MOVEW`. The mounted image responds deterministically. An external backend can
complete on any later guest edge. [Disk controller](spec/devices/mmio-v13.md) ·
[Backend interface](spec/abi/c-odin-v21.md)

The desktop checkpoints changes about once a second and again when it closes. Headless MCP
checkpoints when a tool returns, and the monitor checkpoints at the end of a run. Each checkpoint
replaces the complete image atomically at a filesystem boundary. Use a persistent copy of
`build/system.img` for your own work so rebuilding the system image leaves your files available.
Run `cons32-disk` against a closed image.

The 32 MiB block medium holds a FAT-simple file system with nested directories. The kernel and the tool use version 3 ([spec](spec/disk/fat-v3.md)), the 32 MiB geometry of version 2, which has 40-byte case-insensitive names and a change stamp on every entry ([spec](spec/disk/fat-v2.md)). Versions 1, with 8.3 names ([spec](spec/disk/fat-v1.md)), and 2 are 8 MiB images, read only by `upgrade`. `cons32-disk` builds and edits image files that the monitor and desktop load as the medium:

```sh
build/cons32-disk disk.img format
build/cons32-disk disk.img mkdir /SYS
build/cons32-disk disk.img put build/print.c32n /SYS/PRINT.C32N
build/cons32-disk disk.img ls /SYS
build/cons32-disk disk.img write build/print.c32n /SYS/PRINT.C32N
build/cons32-disk disk.img append log.txt /SYS/LOG.TXT
build/cons32-disk disk.img get /SYS/PRINT.C32N out.c32n
build/cons32-disk disk.img rename /SYS/LOG.TXT /Old-log.txt
build/cons32-disk disk.img rm /SYS/PRINT.C32N
build/cons32-disk disk.img ls -l /
build/cons32-disk old-v2.img upgrade
```

`put` creates a file, `write` creates or replaces one, `append` extends one and `rename` moves one (the spec fixes which clusters and slots each uses). Every change is written to a copy that replaces the image only on success, so a failed command leaves the image unchanged.

## Design and status

| Area | Status |
| --- | --- |
| Research and provenance | [CADR analysis](docs/research/cadr.md), [source provenance](docs/provenance/sources.md) and [decision records](docs/adr/0001-0005.md) |
| Processor | [CPU v1 datapath and timing](spec/microarchitecture/processor-v1.md), [microcode encoding v1](spec/microcode/format-v1.md), [C/Odin ABI v13](spec/abi/c-odin-v13.md) and decisions [0009](docs/adr/0009-cpu-v1.md), [0010](docs/adr/0010-phase5a-platform-and-compiler.md) and [0011](docs/adr/0011-phase5c-kernel.md). The [v0 design](spec/microarchitecture/processor.md) is retired |
| VM | [Synchronous memory bus](spec/bus/memory-v5.md), trace monitor, [snapshots](spec/snapshots/format-v11.md), headless and desktop attach MCP and [architecture decision](docs/adr/0006-phase2-memory.md) |
| Native programming | [Packed native ISA v6](spec/isa/native-v6.md), 16-bit slots, full-width long operands, even byte PCs, tagged fixnums and cons cells. Sequential single-microword operations can dispatch one per clock. |
| Peripherals | [MMIO map and protocol](spec/devices/mmio-v8.md), the [FAT-simple disk format](spec/disk/fat-v2.md), text mode, interrupt controller, SDL desktop, monitor exports and MCP input, mailbox and console |
| Graphics | C17 reference model, SDL display and headless export implemented. [Plan G1](docs/superpowers/plans/2026-11-26-graphics-device.md), [host measurements](docs/superpowers/specs/2026-11-26-graphics-design.md#open-measurements) and [ADR 0013](docs/adr/0013-graphics-device.md) (Proposed) |
| Copper and Blitter | Dual Copper lists, graphics-memory blits and explicit page flips implemented. [ADR 0017](docs/adr/0017-copper-blitter.md) (Proposed) and [delivery graph](docs/superpowers/plans/2026-11-27-copper-blitter-delivery.md) |
| Sound | Device and host support ([S1](docs/superpowers/plans/2026-11-26-sound-hardware.md)) and kernel MOD player, synth demo and generated MOD ([S2](docs/superpowers/plans/2026-11-26-sound-software.md)) implemented. `make test-sound` and `make test-sound-software` verify them |
| Compiler | `cons32cc` for C and [HolyC32](spec/lang/holyc32-v1.md), the [C builtins](spec/lang/c-builtins-v1.md) for the kernel, the [C calling convention](spec/abi/c-calling-v1.md), [ELF relocatable objects](spec/abi/elf-v1.md) checked by the `elflink` test linker, the `ld` object linker, the freestanding runtime and the self-check |
| Kernel | [Interface v2](spec/abi/kernel-v2.md), on [v1](spec/abi/kernel-v1.md): boot, the null page, the system heap, the page pool, the symbol table and shims, the info block, tasks, the file system, the loader, console input and the HolyC32 shell, and the kernel-aware MCP tools `crash_report`, `task_list` and `symbol_lookup`. [Interface v5](spec/abi/kernel-v5.md) adds virtual consoles |
| Later machine work | Self-hosted compiler and HolyC32 REPL, Lisp, MCP resources and remote/multi-client control |
| Hardware work | [FPGA migration and verification plan](docs/fpga-and-verification.md). RTL and physical testing remain future milestones. |

The v1 encoding and capacities are provisional. The C and Odin test suites use independent expected values and exercise both taken and untaken branches, edge-level visibility, reset/replay and the stdio protocol.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
