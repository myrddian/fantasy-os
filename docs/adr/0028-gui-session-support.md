<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0028 · Kernel support for the GUI session

**Status:** Proposed. It implements step 2 of the [GUI shell design](../superpowers/specs/2026-11-28-gui-shell-design.md), which the owner approved on 2026-11-28. Items marked *ruling* were decided by the writer and are open to the owner's correction.

## Context

[ADR 0027](0027-virtual-consoles.md) made every task write to a kernel virtual console. The GUI shell now has to show those consoles in tiled panes at 1024 × 768, give programs pixel panes, hand the whole screen to full-screen programs, and still be driven by tests through MCP. The hardware and the current kernel limit how this can work:

- **Screen modes.** The text plane is shown only at 640 × 480 (`spec/devices/mmio-v4.md`). At 1024 × 768 the shell must draw every glyph itself, from the 8 × 16 font in Font RAM.
- **The Blitter** can't read main RAM (`spec/devices/mmio-v5.md`). Its sources are graphics scratch (256 KiB, of which LIBGFX hands out 192 KiB), tile RAM, the maps and buffered pages.
- **Graphics ownership.** `GraphicsAcquire` belongs to one task and is released only when that task ends. A program that calls `gfx_open` while the shell owns graphics gets -6.
- **Missing console calls.** A console can't be resized, another console's cursor can't be read, and no event says a pane changed size.
- **The rescue key** (Ctrl+Alt+F1) shows console 1 but leaves the display mode alone, so in a graphics mode nothing visible happens.
- **MCP** reads only text RAM, so a GUI session at 1024 × 768 can't be seen by `console_read`.

This extends ADR 0011 (MCP records), ADR 0013 and ADR 0017 (graphics ownership), and ADR 0027. The new semantics go in `spec/abi/kernel-v6.md` and `spec/abi/libgfx-v2.md`.

## Decision

### 1. Console size and cursor

| Call | Effect |
| --- | --- |
| `I32 ConResize(I32 id, I32 w, I32 h)` | Resizes a console the caller owns |
| `I32 ConCursor(I32 id, I32 *x, I32 *y)` | Reports any console's cursor |

- **What `ConResize` keeps.**
  - The grid is reallocated, and the bottom rows that fit are kept, left-aligned (*ruling*).
  - The cursor is clamped into the new grid, and the change counter is bumped. The cursor first moves with its row, to y + h − height, and is then clamped, so a grown console keeps it on its text (*clarification*, GUI G1 Task 1; `spec/abi/kernel-v6.md`).
- **The resize event.** `ConResize` queues a new event type 8 on that console: width in bits 7:0, height in bits 15:8.
  - `GetChar` skips it.
  - `ConPush` refuses type 8, because only the kernel sends it.
  - A program that ignores the event keeps working, clipped to its pane, as the design requires.
- **Errors** are the ADR 0027 codes:
  - -4 for a bad id or size;
  - -3 when no pool run is free (the old grid is then kept);
  - -1 when the caller isn't the owner;
  - -6 (busy) when writes the resize cannot pause, such as a program printing inside `ProgramLock`, kept it from swapping in a bounded number of passes (the old grid is then kept; *addition*, GUI G1 Task 1; `spec/abi/kernel-v6.md`).

### 2. Pixel consoles

| Call | Effect |
| --- | --- |
| `I32 ConCreatePixels(I32 w, I32 h)` | Makes a console with a pixel surface |
| `I32 ConSurface(I32 id, U8 **pixels, I32 *w, I32 *h)` | Gives a console's surface |
| `I32 ConDamage(I32 id, I32 x, I32 y, I32 w, I32 h)` | Marks a changed rectangle |
| `I32 ConDamageTake(I32 id, I32 *rect)` | Reads and clears the damage |

- **What a pixel console is.** It is a text console (grid, queue, foreground, inheritance, all as ADR 0027) plus an indexed surface of one byte per pixel in pool pages, owned with the console.
  - The surface is at most 1024 × 768, with `w` a multiple of 4.
  - The pane shows the surface. Text a program prints there goes to the grid, which `ConCells` and MCP still read but the pane doesn't show (*ruling*: it keeps one console model and keeps print-debugging possible).
  - `ConResize` of a pixel console returns -4 in version 1 (*ruling*); the shell resizes a pixel pane by clipping or scaling.
  - **Freeing a surface that is in use.** `ConFree` moves the console's tasks to console 1 as ADR 0027 says, but the surface's pages are given back only when the last task that was on the console ends. A program holding the surface pointer therefore never writes into reused memory.
- **Who may use a surface.** `ConSurface` succeeds for the console's owner and for any task whose console it is, and returns -4 for a text console.
- **Damage.**
  - `ConDamage` merges the rectangle into one damage box per console and bumps the change counter.
  - `ConDamageTake` writes `x, y, w, h` and clears the box; it is owner only and returns 0 when there was no damage.
- **Palette.** `I32 PaletteSet(I32 index, U32 rgb)` writes one raster palette entry.
  - Entries 16 to 255 are shared by every pane and may be set by any task.
  - Entries 0 to 15 may be set only by the graphics owner, since they are the theme's (design, "the current graphics hardware").
- **LIBGFX pane backend (`libgfx-v2`).** When the caller's console is a pixel console, `gfx_open(CONS32_GFX_DEFAULT, 0)` opens a pane session on its surface instead of the hardware. The calls stay the same:
  - The drawing calls draw into the surface on the CPU: clip, pixel, lines, rect, fill, text, bitmaps, blit and keyed blit, with bitmaps held in RAM.
  - `gfx_palette_set` goes through `PaletteSet`.
  - `gfx_present` reports the damage since the last present.
  - `gfx_wait_frame` waits for the next frame.
  - The scene engine, the Copper and buffered bands return `CONS32_GFX_REFUSED`, because those calls belong to full-screen programs.
  - Every other mode, opened on any console, keeps today's hardware session.

### 3. Lending the screen to a full-screen program

| Call | Effect |
| --- | --- |
| `I32 GraphicsLend(I32 on)` | Lets the owner's graphics be borrowed |
| `I32 GraphicsResume(I32 task)` | Gives the screen back to a held program |

- **Borrowing.** While the graphics owner has `GraphicsLend(1)` set, another task's `GraphicsAcquire` succeeds instead of returning -6.
  - The kernel saves the lender's seven display registers, as for any acquire, and makes the borrower the owner.
  - It shows the borrower's console, so its keys go straight to it.
  - It queues event type 9 for the lender: subtype 1, "lent", in bits 7:0, and the borrower's task id in bits 15:8.
  - The lender must stop touching graphics hardware until it gets the screen back; ownership stays cooperative.
- **The return key, Ctrl+Alt+F2 (*ruling*).** The kernel holds the borrower and takes the screen back to the lender:
  1. It saves every graphics region the borrower can write: both 1024 × 768 pages, scratch, tile RAM, the maps, sprite RAM, the Copper banks, both palettes and the display registers. They go into pool pages, about 2.3 MiB.
  2. It stops the borrower being scheduled, a new task state shown as `held`.
  3. It silences sound the way a task's end does.
  4. It restores the lender's display registers and makes the lender the owner again.
  5. It shows the lender's console and queues event type 9 with subtype 2, "held".
- **After a hold,** the shell asks the user whether to end the program or keep it held.
  - `TaskKill` ends it and frees the saved state.
  - `GraphicsResume(task)` restores the saved regions and registers, un-holds the task and lends the screen again.

  - **If the pool can't hold the save,** the return key ends the borrower instead, and the event is subtype 3 with bit 16 set (*ruling*). The user asked to leave, and ending is the only safe way out without the save.

  This is the design's "keeps running or is ended": a kept program is paused rather than racing the shell for the hardware (*ruling*). A save and a restore each take about 0.1 to 0.4 s.
- **The end of a borrower** works as task end does today: the display registers are restored and ownership goes back to the lender. The kernel then queues event type 9 with subtype 3, "returned".
- **The lender.** A lender that ends first frees nothing early; the borrower keeps the screen until it ends. Only the session program, or a task started from it, ever lends (*ruling*).
- **Event delivery.** Type 9 events go to the lender's console. `GetChar` skips them, and `ConPush` refuses them.

### 4. The rescue key in a graphics session

- **When the display is in a graphics raster,** Ctrl+Alt+F1 does three things:
  1. It saves the seven display registers and palette entries 0 to 15.
  2. It sets raster 0 text mode and reloads the text palette.
  3. It shows a rescue console running `/BIN/SHELL`, which the kernel creates the first time and owns. Ctrl+Alt+F1 again, or that SHELL ending, restores the saved display and shows the previous console.
- **With a text-only session,** the key keeps ADR 0027's behaviour of showing console 1, so today's SHELL tests are unchanged.
- **The GUI** keeps running underneath, so a hung shell can be found and killed from the rescue SHELL. Session supervision then restarts it.

### 5. The MCP console record

- **Where it lives.** Info-block word 18 holds the console record's address (word 15 until the merge with main, where the guest workspace bridge already held words 15 to 17), and the record's first word is its version, 1.
- **What it holds.** For each of the 64 console ids:
  - kind (0 free, 1 text, 2 pixel);
  - owner task;
  - width and height;
  - ring top;
  - grid address;
  - cursor x and y;
  - change counter;
  - shown flag;
  - surface address and surface size.
- **Updating it.** The kernel updates an entry with its sequence word written last, as for the crash record, so the host never reads a half-written entry.
- **As built** (*clarifications*, GUI G1 Task 2; `spec/abi/kernel-v6.md#the-console-record` has the layout):
  - The ring top, the cursor and the change counter move with every character, so an entry holds the addresses of those words in the kernel's console object, not copies. The host reads them while the machine is stopped, and nothing is copied as a console is printed on (ruling G1-R5).
  - Each entry and the request slot also carry the console's serial, so a request never reaches a console made at the same id after the host read the record.
  - The tick pushes at most 4 of a request's events, so a request of 16 takes 4 ticks. Such a tick may keep interrupts off for about 13,042 clocks, the one exception to the 8,295-clock limit, and only while an MCP host is sending (ruling G1-R7).
- **The request slot.** The record ends with one slot for host requests: a sequence word, a done word, a console id, a count and up to 16 events. The kernel's timer tick pushes a pending request with `ConPush`'s rules and then sets done to the sequence. This makes the record writable by the host, an extension of ADR 0011, which so far allowed only reads (*ruling*).
- **New MCP tools:**

  | Tool | What it does |
  | --- | --- |
  | `console_list` | Lists the console table |
  | `console_cells` | Reads one console as text lines, un-wrapping the ring |
  | `console_send` | Types text or pushes events into one console through the request slot, running clocks until done |
  | `frame_read` | Reads a rectangle of palette indices from the displayed raster page |

  `console_read` keeps reading text RAM.

## Consequences

- **The GUI shell can be built in plain HolyC32 on documented calls,** and tests can drive it pane by pane.
- **A held program costs about 2.3 MiB** of the 16 MiB machine while it is held.
- **The kernel gains new pieces:** a new task state, a host-writable record and a second graphics-ownership path. Each is small, but each needs its own tests.
- **Pixel panes are drawn by the CPU.** If composing them proves too slow, a later hardware ADR can add graphics scratch, as the design foresaw.
- **Multiple surfaces per task** wait for project 3. The Lisp world's logical processes will need LIBGFX sessions opened on a named console (`ConUse` or `gfx_open_console`), with one world task owning several consoles.

## Open items

- Whether Ctrl+Alt+F2 suits full-screen games that read Ctrl and Alt themselves.
- Finding a pane's tasks. `KTaskInfo` has no console field and there is no `ConTasks` call, so the GUI cannot find every task on a pane's console. On `close` it kills the pane's program and that program's descendants, found through the task table's parent field (GUI plan G2 rulings R2 and R2a). That works even after the program has ended, unless its id has been reused. It misses a task whose parent ended earlier and a task started on the console some other way. A console field, or a call that lists or ends a console's tasks, would close the gap; ADR 0027's orphan item still applies.

## Amendment 1 (2026-11-29): the GUI on the new hardware

After this ADR was written, the owner had three hardware ADRs built, and found that the GUI budgets assumed a 40 MHz clock when CONS-32 runs at 16 MHz, a frame of 266,666 edges. This amendment rebuilds the GUI's kernel support on that hardware. Where it conflicts with the sections above, it wins.

- **[ADR 0029](0029-fast-block-operations.md):** fast block operations, MOVER, FILLR and MOVEK.
- **[ADR 0030](0030-glyph-plane.md):** the glyph plane, the Blitter interrupt and lock waits.
- **[ADR 0031](0031-blitter-v2.md):** Blitter v2, raster regions and Copper targets.

### A1. Text consoles and the graphics console (owner)

Hardware text mode is one way to show a virtual console, as Linux shows text consoles beside its graphical one. This replaces §4's rescue key and §3's return key.

- **Ctrl+Alt+F1 to F9 show consoles 1 to 9 full-screen in text mode.** The kernel saves the display, sets raster 0 text mode, reloads the text palette and shows that console through the text plane, which the kernel already mirrors. A console larger than 80 × 30 shows its bottom-left 80 × 30, where the newest output is.
- **Ctrl+Alt+F12 shows the graphics console,** which is the session program's console when the session uses graphics (the GUI). Switching back restores the saved display: raster and mode, palette, glyph plane, region table, Copper selects and presentation registers. The GUI keeps running the whole time, so a hung GUI can be found and killed from console 1's SHELL. Session supervision then restarts it.
- **Holding a full-screen program.** Ctrl+Alt+F12 also does what §3's Ctrl+Alt+F2 did: while a borrower holds the screen, it holds the borrower and gives the screen back to the lender. Ctrl+Alt+F2 now just shows console 2 (*ruling*: one key means "back to the GUI" in every case).
- **Text-only sessions are unchanged.** Ctrl+Alt+F1 shows console 1, as ADR 0027 says, and SHELL tests see no difference.
- **Pixel consoles in text mode** show their text grid, which §2 keeps for print debugging.

**As built** (GUI G1 Task 6; `spec/abi/kernel-v6.md#console-switching` has the details):

- **What is saved.** Raster 0 with MODE 1 shows the opaque text plane over everything, the glyph plane is never drawn there, and text takes the working palette, which the display Copper does not override (peripherals v4, v5 and v10). So the kernel keeps only MODE, RASTER and palette entries 0 to 15, and leaves the glyph plane, the region table, the Copper selects and the presentation registers as they are: they are exactly the owner's when it gets the screen back, and none of it needs stepped copies.
- **The rescue key always works (ruling G1-R20).** A graphics sequencer job drawing on a raster page refuses any change of RASTER. So the first key over graphics ends the owner's graphics jobs, as a borrow does, and `SeqOpen` refuses it new ones (-6) until Ctrl+Alt+F12, after which it opens new ones. Text mode is entered once the ended jobs have drained.
- **In steps.** The key only ends the jobs; the timer tick then enters text mode and, a tick later, shows the console. A key for another text console while text is shown is also shown by the next tick. Ctrl+Alt+F12 writes the display back in the key and shows the owner's console at the next tick. Each key and tick over graphics keeps interrupts off for at most about 6,400 clocks (`make bench-console`, with the owner on a console of its own); doing it all in the key measured up to 10,945. Without a graphics owner a key shows at once, about 6,900.
- **The owner runs on, unseen and untold (ruling G1-R19).** No event goes to it; its reads of RASTER and MODE show text mode meanwhile, so LIBGFX's routing checks report a conflict for flips and presents. Its `PaletteSet` of entries 0 to 15 goes to the kept entries. MODE and RASTER are written back only while they still hold text mode, so an owner that wrote them itself keeps its own.
- **Changing hands.** A borrow and a `GraphicsResume` first give the owner its display back, so what lending keeps is the owner's own, and return -6, changing nothing, if that write were refused; the keys F1 to F9 do nothing over graphics while a borrow settles, a hold saves or a resume restores; an owner's end forgets the kept display, so the console's display comes back with the text palette. Ctrl+Alt+F12 over a borrower gives the borrower its display back before the hold saves it (Review Focus 6).
- **The view.** Only a show by one of these keys takes the bottom-left 80 × 30 of a larger console; `ConShow` keeps kernel v5's top-left view, so no existing test or program sees a change. Without a graphics owner the keys only show consoles, at once, and Ctrl+Alt+F12 is not taken. Ctrl+Alt+F2 to F9 are taken in text-only sessions too (ruling G1-R18).

### A2. What the GUI draws with

| Pane content | Mechanism | Cost per frame |
| --- | --- | --- |
| Text panes | Glyph plane cells, written from a RAM copy of each console's grid | A changed row is about 128 word writes. A full screen is about 6,144 words, under a quarter of a frame |
| Text pane scrolling | `memmove` of that pane's cell rows in the glyph map, through LIBGFX's checked MOVEW | About 10 edges per cell |
| Pixel panes | MOVER of damaged rectangles from the console's RAM surface to the draw page | 2.56 edges per byte. A full 320 × 240 pane is 0.74 of a frame |
| Pixel pane hardware scroll (optional) | A raster region per pane | One register write |
| Chrome and icons | A Blitter queue started at vertical blank, using expand for 1-bit icons | About 138 CPU edges per entry |
| Themes | Palette entries 0–15, plus display-Copper palette moves for gradients | None per frame |

The glyph plane's 8 × 16 cells replace the GUI's own glyph drawing (§2's pane backend still draws text into pixel panes on the CPU). The Friendly theme's large font is a 16 × 16 glyph set selected per band with the display Copper's GLYPH targets.

### A3. Lending the screen: the save list

§3's save gains these regions:

- the glyph map and glyph RAM (80 KiB);
- the glyph registers;
- the region table (512 bytes);
- BLIT_MODE, BLIT_END_XY and the queue registers.

Before the save, the kernel cancels any running queue and waits for the Blitter to go idle, as task end does. The borrower starts with:

- the region table at its reset identity;
- the glyph plane off;
- BLIT_MODE replace;
- BLIT_QUEUE_CONTROL clear.

The save uses MOVEW. At about 10 edges a word on the device path, 2.4 MiB is about 6.3 M edges, 0.4 s. It must run in steps that keep interrupts on between them, as §3 said.

**As built** (*clarifications and rulings*, GUI G1 Task 5; `spec/abi/kernel-v6.md#lending-the-screen` has the details):

- **Measured times.** With both private 1024 × 768 pages saved, 2.2 MiB in all, the save takes 8,088,235 edges (0.51 s at 16 MHz), from the borrower's last instruction to the lender's held event, and `GraphicsResume` takes 8,149,879 edges (0.51 s). A borrower in direct mode saves one page, 1.4 MiB: 5,277,470 edges (0.33 s) and 5,214,232 (0.33 s). These are after the Task 5 review's second fix round, which copies in steps of 256 words, each under the lock, and holds and lets go of the hold's tasks in steps; with steps of 512 words they were 7.65 M, 7.71 M, 4.96 M and 4.88 M, and before any lock per step 7.31 M, 7.33 M, 4.78 M and 4.67 M. They come from `make bench-lend` (`tests/integration/kernel/lend.sh`), which prints them and checks nothing; emulated edges do not depend on the host (`docs/research/perf-log.md`). The buffered save is about 15 % over A3's estimate because it also waits for the Blitter, a vertical blank, the buffered mode and two flips.
- **Who copies.** The input interrupt cannot copy 2.2 MiB, and making a task there kept interrupts off for 26,686 clocks (`make bench-console`), so `GraphicsLend(1)` makes a kernel task, `HOLD`, at system priority, which `TaskKill` refuses, and the key only readies it: 4,825 clocks (5,441 once Task 6 put the console keys in front of it). `HOLD` stays while a screen is lent or borrowed or a borrower is held, so the key works again on a borrower resumed after `GraphicsLend(0)`. It is readied only while it is parked between holds, never while it waits for a frame or the Blitter during a save, whose wait lists share the ready-queue link. `GraphicsResume` copies in the caller's time. The copies run in MOVEW steps of 256 words, about 3,100 clocks and up to 6,000 with an interrupt served at a step's end, each under the lock, so a borrower's end never meets a step half done (*ruling*). A step of 512 words measured up to 9,986 clocks that way, over the 8,295-clock limit.
- **Guards** (Task 5 review). A borrow returns -6, changing nothing, while a `GraphicsResume` restores, while another borrow is under way and while a graphics job drains; the hold key ignores a borrow that has not given the borrower its start; and `GraphicsResume` returns -6 while the save still runs. A lender that ends while a borrow waits for its sequencer jobs to drain takes the borrow with it: the borrow returns -6, since another task may own the screen by then.
- **Lost words.** A word a device still refuses after 8 frames, or a buffered mode or flip that never comes, is a loss: a lossy save ends the borrower with `0901xx03`, as one that does not fit, and a lossy restore gives -5 and leaves the borrower held with its save (*ruling*).
- **What is held.** The borrower and the other threads of its program, so a game's music thread does not race the shell; when the borrower is a thread of the lender's own program, only the borrower. `HOLD` holds them four task-table entries at a step, each step under the lock on its own, since one walk of all 64 entries kept interrupts off for 10,518 clocks. It waits before holding a task that is in a file call, so a held task never keeps the file system lock, and walks again when a task was made during the walk, so a thread started between steps is held too. A hold that ends lets its tasks go and frees its runs in steps the same way: in one go that took 32,015 clocks at the end of `GraphicsResume` (*ruling*).
- **The pages.** The CPU window maps only the draw page of a buffered raster, so a buffered borrower's two private pages are read and written through a flip. A borrower in direct mode saves the direct store alone. The 640 × 480 raster, which the GUI does not use, and the direct store of a buffered borrower are not saved (*ruling*).
- **Registers beyond the list.** The hold also keeps the scene, background and Blitter argument registers, 35 words in all, since they are as cheap to keep and a program would otherwise find the lender's values (*ruling*).
- **The sequencer** (rulings G1-R13 and G1-R16). A borrow ends the lender's graphics sequencer jobs, a hold ends the held tasks' graphics and sound jobs, and `GraphicsResume` ends the caller's graphics jobs, as `SeqClose` does; their handles then give -4. A running list cannot be paused and continued, so the jobs are ended rather than held. While such a job drains, the borrow and `GraphicsResume` give -6, and `HOLD` waits before it saves.
- **Limits.** At most four borrowers are held at once. The key does nothing more while a save of that borrower runs or after its lender has ended; `GraphicsLend(1)` gives -7 when no task slot is free for `HOLD`. A lender's end also ends the borrowers it holds, which nobody could resume (*ruling*).
- **`PaletteSet`** keeps its per-task rule: the borrower may set entries 0–15 while it owns the screen and the lender gets -1, and a thread of the owner's program gets -1 either way (*ruling*, the Task 3 review's question).
- **`GraphicsResume`** gives -6 while a borrower has the screen, and queues the lent event again when it lends the screen back (*addition*).

### A4. A scene lease for windowed games

The scene engine renders a scene of up to 640 × 480, and composition places it anywhere on the 1024 × 768 raster (ADR 0031 §5). So a game can run in a pane while the GUI keeps the screen.

**New calls.**
- `I32 SceneLease(I32 task)` lends the scene engine to a task. Only the graphics owner may call it.
- `I32 SceneReturn(void)` gives it back. The lessee may call it, and task end calls it.

**What the lessee owns:**
- the scene registers;
- tile RAM;
- the maps;
- the sprite table;
- the scene palette;
- the scene Copper banks;
- SUBMIT.

**What the GUI keeps:**
- the raster and the presentation registers (PRESENT_ORIGIN, the clip and the key place the game in its pane);
- the display Copper;
- the glyph plane;
- the regions.

**The Blitter stays with the graphics owner (*ruling*).** The lessee gets no Blitter in version 1:
- its LIBGFX scene session refuses blits with `CONS32_GFX_REFUSED`;
- it moves tiles with MOVER and MOVEK, which reach tile RAM through the CPU.

Sharing the Blitter queue between two owners waits for a later ADR.

**Enforcement is cooperative,** like graphics ownership today. The lessee's LIBGFX checks the lease, and the kernel records it so task end can return it.

**As built** (GUI G1 Task 7; `spec/abi/kernel-v6.md#the-scene-lease` and `spec/abi/libgfx-v2.md#scene-sessions` have the details):

- **One rule for authority.** The lessor is always the graphics owner. The lease returns when the lessee calls `SceneReturn` or ends, and whenever the owner's authority moves or ends: its end, a borrow of its screen, the hold of a borrower that leased, its `GraphicsResume` (the restore rewrites the scene) and any other change of owner. `SceneLease` gives -6 while the screen changes hands. A text console over the owner keeps the lease, as the owner keeps running unseen (G1-R19); `GraphicsLend` alone changes no authority and keeps it too.
- **A return writes nothing.** The owner gets the scene engine as the lessee left it, so the last published scene stays in the pane after the lessee traps (Review Focus 7).
- **The sequencer.** A graphics sequencer job needs the graphics claim, so a lessee gets -1 from `SeqOpen` for one and has none to end; mmio-v12 has no scene-only authority.
- **`SceneLessee`** (*addition*). LIBGFX checks the lease on every scene call. A third export, `SceneLessee`, appended after `SceneReturn`, reads the lessee's id without the lock, so the check and the call's writes share one span with interrupts off and no return can fall between them.
- **The lessee's session.** `gfx_open(CONS32_GFX_DEFAULT, 0)` by the lessee opens a scene session: the scene calls, the scene Copper and `gfx_wait_frame` work, everything the owner keeps is refused with `CONS32_GFX_REFUSED`, and after a return the scene calls give `CONS32_DEVICE_CONFLICT`. While a lease is held the owner's own scene calls are refused, but `gfx_scene_compose` stays the owner's.

### A5. Faster console scrolling in the kernel (ruling R14 of the block-operations plan)

The kernel's presenter and grid code gain the block path, so console scrolling stops costing 64,305 clocks:
- one MOVEW per repainted row into text RAM;
- FILLW for blank rows;
- one row per `kernel_lock`, which keeps interrupts-off spans short;
- a loop fallback when MOVEW returns a refusal.

This extends ruling R9's arch layer to the kernel's console code, and those calls stay in `kernel/vcon_*.c`. `make bench-console` measures it.

### A6. MCP `frame_read` reads what is shown

With the glyph plane, regions and scene composition, the raster page is not what the screen shows. `frame_read` returns the composed RGB of a rectangle from `cons32_video_compose`. The host already uses that for frame export. A `layer` argument can instead ask for the raster page's indices, as §5 first said.

### A7. Budgets at 16 MHz

The GUI's budgets are measurements, reported by `make bench-gui` and never asserted. They are 16 MHz figures, where a frame is 266,666 edges:

| Case | Budget |
| --- | --- |
| An idle frame | ≤ 5,000 edges (about 2 %), with the GUI waiting for the frame |
| One 80 × 30 pane scrolling a line every frame | ≤ 40,000 edges |
| A full repaint of the whole screen of text | ≤ 80,000 edges |
| A 320 × 240 pixel pane fully presented | ≤ 200,000 edges |
| Typing | A key reaches its console within one frame |

**Measured (GUI plan G2 Task 2, for the owner).** `make bench-gui` with the text-pane renderer of `system/gui/text_pane.HC` gives:

| Case | Measured | Budget |
| --- | --- | --- |
| Idle, full-area pane | 1,722 edges a frame, at most 3,203 | Met |
| One 80 × 30 pane scrolling a line a frame | 161,266 edges a frame, at most 180,457 | Over, about 4 × |
| Full repaint of 128 × 48 cells of text | 544,416 edges | Over, about 7 × |
| A key to the focused console | 72,738 edges on average, at most 139,051 (0.52 frames) | Met |

Where a scrolling frame goes, profiled with `TimeEdges` around each step:

- **`ConCells`, about 41,000 edges.** The kernel copies the 4,800-byte grid at about 8.5 edges a byte. A5's block path covers the presenter and the grid's own scrolling, not this copy.
- **Row compares, about 40,000 edges.** After the scroll is found, the 29 kept rows are still compared with the shadow to be sure of them, about 1,160 words at about 35 edges each.
- **Row writes, about 71,000 edges.** Each of the 30 rows is one `gfx_glyph_cells` call: about 800 edges of checked MOVEW and about 1,600 of call and check overhead. A scroll writes every row again, since LIBGFX has no map-to-map move. The shadow is a ring of rows, so no RAM moves.
- **Converting the new rows** to glyph words costs about 50 edges a cell, so about 12,000 edges for two rows. A full repaint converts all 5,504 pane cells, about 290,000 edges, besides about 67,000 for `ConCells` and 136,000 for 43 row writes.

The budgets assumed only the map writes. Reaching them needs one or more of these:

- a block copy in `ConCells`;
- a kernel call that reports which rows changed, so the GUI reads and compares only those;
- a multi-row `gfx_glyph_cells` or a glyph-map move in LIBGFX;
- glyph-plane hardware that takes console cells in their text-attribute form through a textmap, so no cell is converted on the CPU.

**Measured (GUI plan G2 Task 5, for the owner).** `make bench-gui` with a 320 × 240 pixel pane whose program marks its whole surface changed and presents every frame (`/BIN/TST/PAINTER F`) gives 265,414 edges for each GUI draw that copies it, at most 268,582, against the budget of 200,000: over by about 33 %. The draw is `ConDamageTake` and `gfx_raster_copy` of the 76,800 bytes from the surface to the draw page (`system/gui/pixel_pane.HC`, ruling R16). The `MOVER` itself is about 198,000 edges, 2.58 edges a byte, which is ADR 0029's measured rate (196,525). The rest is the route check. A borrow may land in the middle of the GUI's draw, so `gfx_raster_copy` checks the session's route and copies in one span with interrupts off. Its bands are sized for about 2,560 edges of `MOVER`: 3 rows of this pane, 80 bands, about 840 edges each for the mask, the route check and the descriptor. The `make test-libgfx` probe measures a band's masked span at 4,281 edges at most (320 × 3, the call's own checks included), and 4,101 for the narrowest band, 1 × 108. With an interrupt handler served at its end, up to 3,915 clocks, the worst is about 8,196, under the 8,295 limit. That worst case is derived, not measured: it is the measured band plus the handler cost recorded in `docs/research/perf-log.md`. A first version with 2,048-byte bands measured 236,269 but could keep interrupts off for over 10,000 edges with a narrow rectangle. An unchecked inline `MOVER` measured 204,788 but could write into a borrower's page. A cheaper route check than LIBGFX's `gfx_guard` would bring the figure toward the `MOVER`'s own cost. At about 2 frames a copy, the GUI presented the pane about 29 times a second in this run. Two further costs fall outside the figure:

- **A program drawing at the same time.** The program and the GUI run at the same priority, so a program that repaints its whole surface every frame runs in the middle of the GUI's copy: with `PAINTER` filling all 76,800 bytes a frame, the unchecked copy measured about 323,000 edges of wall time, the fill's FILLR included.
- **The second page.** A buffered page keeps its contents after a flip, so a rectangle copied to one page is copied to the other at the next draw. A pane that changes every frame copies its damage once a frame; one that changes once costs two copies.

The `gfx_present` that follows waits for the flip at the next vertical blank, which the GUI's next turn then takes as its frame wait.

**Latest measured (GUI plan G2 Task 6, for the owner).** After icons, borders and theme switching, `make bench-gui` gives:

| Case | Measured | Budget |
| --- | --- | --- |
| Idle | 2,854 edges a frame, at most 4,982 | Met |
| One 80 × 30 pane scrolling a line a frame | 170,828 edges a frame | Over, about 4.3 × |
| Full repaint of 128 × 48 cells of text | 567,935 edges | Over, about 7.1 × |
| A 320 × 240 pixel pane fully presented | 267,954 edges a copy, at most 268,581 | Over, about 34 % |

**Latest measured (present costs, Amendment 2, for the owner).** With `ConRows`, `gfx_glyph_rows`, `gfx_glyph_move` and the cheaper band check of `gfx_raster_copy`, `make bench-gui` gives:

| Case | Before (G2 Task 6) | Measured | Budget |
| --- | --- | --- | --- |
| Idle | 2,858 edges a frame | 2,880, at most 4,998 | Met |
| One 80 × 30 pane scrolling a line a frame | 170,830 | 63,448, at most 85,206 | Over, about 1.6 × |
| Full repaint of 128 × 48 cells of text | 575,581 | 149,454 | Over, about 1.9 × |
| A 320 × 240 pixel pane fully presented | 267,956 a copy | 231,437, at most 233,661 | Over, about 16 % |
| A key to the focused console | 72,838 | 72,840 (0.52 frames) | Met |

Where the time goes now, profiled with `TimeEdges` around each step (wall time, so interrupts and other tasks that run in a step count):

- **A scrolling frame, about 63,000 edges.** Moving the 29 kept rows map to map, about 29,000 (12.5 edges a cell, the device path's own cost, which a write from RAM also pays). `ConRows` of the two rows written, about 6,500 with `ConChanged` and `ConCursor`. Converting those two rows and choosing the rows, about 12,000. Writing them, one `gfx_glyph_rows` and the bottom row's `gfx_glyph_cells`, about 10,000. The cursor, about 1,200.
- **A full repaint, about 149,000 edges.** The chrome's four rows and raster, about 52,000, which this work did not touch. The 5,504 pane cells written with one `gfx_glyph_rows`, about 73,000 (13.3 edges a cell). `ConRows` with nothing to copy, about 6,000. A forced repaint whose shadow already holds the console's words converts nothing. One that follows a change of every cell, a new screen of text, also converts each cell, about 46 edges a cell, about 256,000 for 5,504 cells, and copies them with `ConRows`, about 54,000.
- **A pixel present, about 231,000 edges.** The `MOVER`, about 198,000, which is ADR 0029's rate. 60 bands at about 430 edges each, their check, descriptor and call, with the call's own checks, about 1,500.

The budgets that remain over now need hardware, not ABI:

- a glyph-plane scroll per pane, or a textmap that takes console cells in their attribute form, so neither the move nor the conversion runs on the CPU;
- a faster device path for the glyph map, which every write and move pays at 12.5 to 13.5 edges a word;
- a faster raster store for `MOVER`, whose 2.58 edges a byte alone is 99 % of the pixel budget.

### A8. FPGA budget

`docs/fpga-and-verification.md` gains a running block-RAM tally:
- the text plane and font;
- the palettes;
- the Copper banks;
- the glyph map and glyph RAM;
- the region table.

Each is set against the roughly 696 KiB of the reference board. Every later hardware ADR updates it.


## Amendment 2 (2026-12-09): cheaper text and pixel presents

§A7 found the GUI's text-pane and pixel-pane presents over their budgets, with the cost in four places: `ConCells`' copy, LIBGFX's call a row with no map-to-map move, the GUI's compare and convert work, and `gfx_raster_copy`'s check a band. G2 left their fixes out because they are new kernel and LIBGFX ABI (ruling R8). This amendment adds that ABI. `spec/abi/kernel-v6.md#reading-changed-rows` and `spec/abi/libgfx-v2.md` have the details; §A7 has the measurements.

### B1. `ConRows`: only the rows that changed

`I32 ConRows(I32 id, U8 *buf, U32 len, ConRowsInfo *info)` is appended to the kernel v6 exports, after `SeqStartGraphics`. It copies the grid rows written since the reader's last counter into `buf`, in the ring's own row order, and reports:
- the counter it read;
- the ring's top;
- a mask of the rows it copied.

- **Stamps.** Every grid row keeps a stamp, the change counter after its last write. Characters, `ConPutAt`, a scroll's blank row and a clear's rows stamp it. A character costs one more store: `cons32_putc` measured 652 clocks, from 641 (`make bench-console`).
- **The ring order** (*ruling*). A reader that keeps its shadow in the ring's order sees a scroll by k as the top moving by k. Only the blanked row is new, so the scroll needs no row compare. `ConCells` still reads in console order for its other callers.
- **One choice span.** The counter, the top and the rows to copy are taken in one span with interrupts off. Each chosen row is then copied under the lock on its own. A row written after the choice carries a stamp after the returned counter, so the next call copies it, as `ConCells`' tearing rule already allowed.
- **The block path.** Rows go by `MOVEW` (§A5's `vcon_copy_cells`), and so does `ConCells`, which copied with a byte loop.
- **What it costs.** 256 more bytes a console for the stamps, 16 KiB for all 64. A resize's swap stamps every row with one `FILLW`: its longest masked span measured 4,122 clocks at 128 × 64, from 4,019; a loop of stores there measured 4,781. Its spare grid is now blanked with one `FILLW` too, so a resize of a quiet console fell from 79,460 to 68,107 clocks.

### B2. `gfx_glyph_rows` and `gfx_glyph_move`

LIBGFX gains two glyph-plane calls with the session rules of `gfx_glyph_cells`:

- **`gfx_glyph_rows(x, y, cells, stride, count, rows)`** writes many rows from RAM with one `MOVER` on the word path, instead of one call a row. Each call cost about 1,600 edges beyond its `MOVEW`s. A source that meets the data-stack homes, which `MOVER` may not read, goes a row at a time through the staged path.
- **`gfx_glyph_move(dx, dy, sx, sy, w, h)`** moves cells map to map, a `MOVEW` a row, in the order that reads each source row before it is overwritten. A pane's scroll moves its kept rows instead of writing them from RAM. A move within one row whose ranges overlap is refused, since one `MOVEW` runs upward (*ruling*).

A map-to-map word costs about what a word from RAM does, about 12.5 edges. So the move saves the conversion and the calls, not the device path.

### B3. A cheaper band in `gfx_raster_copy`

`gfx_raster_copy` keeps its contract: a route check and a `MOVER` in one span with interrupts off, band by band. Two things change:

- **The check.** Each band compares the route registers inline with a copy of the session's route, taken once a call. It no longer calls `gfx_guard`, and it asks `gfx_guard` for the status only when they differ. The descriptor is set up once a call.
- **The bands** are sized for 3,840 edges of `MOVER`, from 2,560. That is 4 rows of a 320-byte pane, 60 bands instead of 80.
- **The probe.** `make test-libgfx` now bounds a band's masked span by timing two bands less one, so the call's own checks, which come once and mostly with interrupts on, drop out. The widest band measured is 3,775 edges (1 × 162). With the 3,915-clock handler, the worst is about 7,690, under the 8,295 limit. The old probe's whole-call figure, 4,281, would have ruled out larger bands while its call overhead stayed in.

### B4. The GUI

- **`text_pane.HC`** keeps its shadow in the ring's order and reads it with `ConRows`. It no longer compares rows or copies the grid into a second buffer.
  - A scroll moves the kept rows with `gfx_glyph_move`, then writes the rows read with `gfx_glyph_rows`, a run at a time.
  - The bottom row is written alone: all its cells are edge cells. The row a scroll lifts off the bottom is written again.
  - A forced repaint reuses the shadow's glyph words unless the ink tables changed (`pane_inks`, bumped by `TextPaneInks`) or the shadow is new. Switching frames therefore converts nothing.
- **`pixel_pane.HC`** is unchanged: its `gfx_raster_copy` is the cheaper one.

## Amendment 3 (2026-12-12): no save list on a V2 machine

On a Graphics V2 machine the kernel saves no graphics memory at a hold (ADR 0038 §11, owner
2026-12-11): it keeps the borrower's seven display registers, zeroes the working set, publishes
a bind frame and raises the graphics epoch, and A3's save list does not apply. A borrower is held
only if it called `GraphicsRestores(1)`; otherwise the hold key ends it. A V1 machine keeps A3.
See [kernel ABI v9](../../spec/abi/kernel-v9.md#the-hold).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
