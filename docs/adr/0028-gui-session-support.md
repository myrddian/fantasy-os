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
  - The cursor is clamped into the new grid, and the change counter is bumped.
- **The resize event.** `ConResize` queues a new event type 8 on that console: width in bits 7:0, height in bits 15:8.
  - `GetChar` skips it.
  - `ConPush` refuses type 8, because only the kernel sends it.
  - A program that ignores the event keeps working, clipped to its pane, as the design requires.
- **Errors** are the ADR 0027 codes:
  - -4 for a bad id or size;
  - -3 when no pool run is free (the old grid is then kept);
  - -1 when the caller isn't the owner.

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

- **Where it lives.** Info-block word 15 holds the console record's address, and the record's first word is its version, 1.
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
- The Friendly theme's larger font. Version 1 uses the 8 × 16 font everywhere.
