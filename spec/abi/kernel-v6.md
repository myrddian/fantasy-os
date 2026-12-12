<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel ABI v6

Kernel ABI v6 adds the kernel side of the glyph plane and Blitter signalling of
[ADR 0030](../../docs/adr/0030-glyph-plane.md) and [peripherals v10](../devices/mmio-v10.md) to
the [native v6 kernel](packed-native-v6.md), `build/kernel.c32n`, and the kernel support of the
GUI session ([ADR 0028](../../docs/adr/0028-gui-session-support.md), with its Amendment 1). It
otherwise keeps the [kernel v5 ABI](kernel-v5.md): its export shims, the info-block version, the
task-table format and the virtual consoles are unchanged, and the calls below only add to them.
The task table gains one state value, 5 held ([the held state](#the-held-state)).
[Kernel ABI v5](kernel-v5.md) · [Graphics device ownership](kernel-v1.md#graphics-device-ownership) ·
[Interrupt and wait ordering](kernel-v4.md#interrupt-and-wait-ordering) ·
[Blitter signalling](../devices/mmio-v10.md#blitter-signalling)

## BlitWait

On a V2 machine `BlitWait` waits for a quiet device: see [kernel v9](kernel-v9.md#blitwait).

| Call | Result |
| --- | --- |
| `I32 BlitWait(void)` | Returns 0 once BLIT_STATUS BUSY is clear. While it is set, the caller sleeps until interrupt source 7 and then looks again. |

- **Idle.** With the Blitter idle the call returns 0 at once, without a switch.
- **Busy.** The caller blocks and other tasks, and the idle task, run. The timer and every other
  source are serviced as usual while it sleeps. When source 7 wakes it, the caller samples BUSY
  again, so a blit that another task admitted in the meantime is waited for too.
- **Who may call.** Any task, with or without the graphics claim. Call it with interrupts
  enabled, as `WaitFrame`. The idle task cannot sleep, so from the idle task it polls BUSY
  instead.
- **Ending a waiter.** A task that is killed or traps while it sleeps in `BlitWait` leaves the
  wait list before its slot is released, as for `WaitFrame`.

A blit admitted through raw registers retires on its own schedule, up to 1,579,040 edges (2,365,472 in a [v11 logic mode](../devices/mmio-v11.md#logic-modes)) for a
full page, and `BlitWait` sleeps for all of it. LIBGFX issues bands of at most 32,768 edges
([LIBGFX glyph plane and bands](libgfx-v1.md#blitter-bands-and-blitwait)).

A raw-register wait on a Blitter lock longer than 160,000 edges merges timer interrupts, because PENDING is sticky and the tick handler counts interrupts, not edges. `TimeMs` then falls behind, by about 90 ms for a full page. LIBGFX bands never reach this.

## The Blitter interrupt

The kernel enables source 7, BLIT, at boot together with input, Timer 0, Timer 1, sound and
frame, so ENABLE holds `E7` after boot. The handler of
[interrupt and wait ordering](kernel-v4.md#interrupt-and-wait-ordering) services source 7 after
the frame source and before sound. It acknowledges source 7 and makes every `BlitWait` sleeper
ready, in the order they slept, before it chooses the next task. A blit that retires with no
sleeper is acknowledged the same way, so the pending bit never stays set for a later call.

## Graphics task end

The [graphics release](kernel-v1.md#graphics-device-ownership) also writes 0 to GLYPH_CONTROL
when the owner exits, is killed or traps: the glyph plane is disabled from the next vertical
blank and the next owner reads GLYPH_CONTROL as 0. The glyph map, glyph RAM, GLYPH_FONT and
GLYPH_ORIGIN keep their values, as the framebuffer keeps its pixels. `GraphicsAcquire` does not
save the glyph registers.

With [peripherals v11](../devices/mmio-v11.md) the release also ends Blitter v2 work:

- **The queue.** The GRAPHICS_RELEASE write cancels a descriptor queue that waits for the
  vertical blank or runs, under the [v11 cancelling rule](../devices/mmio-v11.md#queue): a waiting
  queue, or one between entries or in a fetch, ends in that write and draws nothing more; one with
  an entry in flight lets that entry retire and starts no later entry. Either way interrupt source
  7 rises once, and `BlitWait` sleepers wake as for any queue end. A program that exits
  before the next vertical blank after `gfx_queue_submit(CONS32_GFX_AT_VBLANK)` therefore leaves no
  work behind.
- **The region table.** The kernel writes the reset table, region 0 the 1024 × 768 identity and
  regions 1–15 zero, so the next owner starts with a plain raster. `GraphicsAcquire` does not save
  the table; the hold's [save list](#the-save-list) does.
- **The vertical-blank bit.** The kernel writes 0 to BLIT_QUEUE_CONTROL, so the next owner's
  first queue starts at once unless it sets the one-shot bit itself.
- BLIT_MODE and the other queue registers keep their values. LIBGFX writes BLIT_MODE before each
  START, and a queue's descriptors carry their own, so the next owner is not affected by a stale
  mode. A program that drives the registers itself sets BLIT_MODE before its first START.

[Lending the screen](#lending-the-screen) uses this release whenever the screen goes back to a
lender, and the hold's [save list](#the-save-list) includes the glyph map and glyph RAM.

## Console size and cursor

| Call | Result |
| --- | --- |
| `I32 ConResize(I32 id, I32 w, I32 h)` | Resizes console id, which the caller made, to w × h cells; 0, -4, -3, -6 or -1 |
| `I32 ConCursor(I32 id, I32 *x, I32 *y)` | Stores any console's cursor column at x and row at y; 0 or -4 |

- **What `ConResize` keeps.** The bottom rows that fit, left-aligned: console row y becomes row
  y + h − height, for the rows that land on the new grid, and each keeps its first min(width, w)
  cells. Every other cell is blank with the console's current attribute. The ring of the
  [v5 grid](kernel-v5.md#virtual-consoles) is read in console-row order, so a console whose ring
  has wrapped resizes as `ConCells` reads it. The attribute and the console's id, owner, tasks,
  input and pointer opt-in are unchanged.
- **The cursor** moves with its row, to y + h − height, and is then clamped into the grid: its
  column to at most w − 1 and its row to 0 … h − 1. Shrinking 80 × 30 to 40 × 10 takes (70, 29)
  to (39, 9), and growing to 128 × 64 takes it to (70, 63).
- **Afterwards** `ConChanged` has moved, a resize event is queued on the console
  ([console events](#console-events)), and a shown console's screen is repainted from the new grid
  before the call returns, as [the shown console](kernel-v5.md#the-shown-console) gives.
- **Results.** -4 for w outside 1 … 128, h outside 1 … 64 (0 is not a default here, unlike
  `ConCreate`), an id that names no console, and the system console, which has no pool run to
  move. -1 when the caller did not make the console. -3 when the pool has no run for the new grid
  and its input: the console is then unchanged, its cells, cursor, counter and queue included.
  -6 (busy) when all 8 of its passes (below) failed, either because writes the resize cannot
  pause kept coming or because input kept arriving faster than its move, so more than 32 events
  were left at every try at the swap: the console is then unchanged in the same way, its spare
  run freed, no resize event queued and its writers let go, and the caller may try again.
- **Memory.** The console's run of pool pages is replaced by one for the new size, as
  [`ConCreate`](kernel-v5.md#the-console-calls) sizes it. The new run is taken before the old one
  is freed, so a resize needs both for a moment. If the caller ends during the call, the console
  is freed with both runs.
- **Interrupts and concurrent output.** No bulk copy runs with interrupts off.
  - The new grid is blanked with interrupts on. The input's queue is copied 32 words at a time,
    and the kept rows a row at a time, each with interrupts off on its own.
  - A pass of the rows that sees the console written, by a character, a cursor move or a step of
    a clear, starts again. So does a pass whose swap finds a write since the pass began.
  - After 4 such passes the resize pauses the console's writers until its swap. A task that writes
    the console in that time, through any console export, sleeps a tick at a time until the resize
    has swapped or the console is gone, and then writes. A write made deeper inside the kernel
    lock, a trap's message or a program's write inside `ProgramLock`, cannot sleep: it is written
    at once, and the resize copies its rows again.
  - After 4 more passes that fail, 8 in all, the resize gives up with -6.
  - Before each try at the swap, the events queued since the queue's copy started are copied 32
    words at a time. The swap takes the new run only when at most 32 are left; otherwise the
    resize goes round again, and that pass counts toward the 8.
  - The swap only sets the console's fields, frees the old run and copies those last 32 or fewer
    events' words.
  - So the grid installed always matches the old grid at the swap: a task printing on the console
    while it is resized loses no line, sees each resize event in order and writes no cell outside
    the new grid.
- **`ConCells` during a resize.** A `ConCells` copy that a resize interrupts, to any size, the
  same size or one with the same number of cells included, stops at the resize and returns the
  new size in bytes, so a caller that sees a size it did not expect copies again.
- **`ConClear` during a resize.** A clear whose console is resized between two of its steps starts
  again from that step on the new grid, so no row of the old grid survives it.
- **`ConCursor`** reads any console, as `ConCells` does. A NULL pointer gets nothing. It is -4,
  writing nothing, for an id that names no console or a pointer whose word is not in RAM.

## Reading changed rows

| Call | Result |
| --- | --- |
| `I32 ConRows(I32 id, U8 *buf, U32 len, ConRowsInfo *info)` | Copies the grid rows of any console written since `info->since` into buf; the grid's size in bytes, or -4 |

`ConRows` lets a reader such as the GUI copy and convert only what changed
([ADR 0028 Amendment 2](../../docs/adr/0028-gui-session-support.md#amendment-2-2026-12-09-cheaper-text-and-pixel-presents)).
`ConRowsInfo` is five u32 words in this order:

| Word | Field | Direction |
| --- | --- | --- |
| 0 | `since`: the counter of the reader's last read | In; out, `ConChanged` as it was before this copy |
| 1 | `all`: not 0 to copy every row | In |
| 2 | `top`: the grid row that holds console row 0 | Out |
| 3–4 | `rows`: bit g of word g / 32 set for each grid row copied | Out |

- **Grid order.** The [v5 grid](kernel-v5.md#virtual-consoles) is a ring, and `ConRows` copies it
  in the ring's own order: grid row g, which holds console row (g − top) modulo the height, goes to
  `buf + g × width × 2`. Rows not copied are left as they are, so a reader keeps one buffer as its
  shadow of the grid. A scroll by k moves `top` by k modulo the height and changes only the row it
  blanks, so a reader sees a scroll as a move of `top`, and `ConClear` and
  [`ConResize`](#console-size-and-cursor) change every row.
- **Which rows.** Every grid row carries a stamp, a value of the change counter after its last
  write: a character, a `ConPutAt`, a scroll's blank row, a step of a clear. A row is copied when
  `all` is not 0, or when its stamp is after `since`, compared modulo 2^32 as a signed difference.
  A new console's rows, and every row after a resize, are stamped with the counter at that moment,
  so a reader's first read should set `all`. A cursor move changes the counter but no stamp.
- **Consistency.** The counter, `top` and the rows to copy are taken in one span with interrupts
  off, at most 64 stamp tests. Each chosen row is then copied with `MOVEW`, under the lock on its
  own. A row written after the choice has a stamp after the `since` returned, so the next call
  copies it; one written between its choice and its copy is copied in its new state, and again
  next time.
- **The buffer.** Rows that do not wholly fit in len bytes are neither copied nor marked. -4 for an
  id that names no console, or an info or buf whose bytes are not all in RAM; then info is
  unchanged.
- **Resizes and frees.** A `ConResize` during the copy stops it and returns the new size, as
  [`ConCells`](kernel-v5.md#the-console-calls) does, so a reader that sees a size it did not expect reads
  again with `all`. A console freed during the copy gives -4.
- **Pixel consoles** have a grid too, and `ConRows` reads it as `ConCells` does.

[`ConCells`](kernel-v5.md#the-console-calls) copies its rows with `MOVEW` too, by the console's
[block path](../../docs/adr/0028-gui-session-support.md#a5-faster-console-scrolling-in-the-kernel-ruling-r14-of-the-block-operations-plan);
its results are unchanged.

## Console events

The kernel queues two event types of its own on a console, beside the
[FIFO's](kernel-v5.md#console-input):

| Type | Bits | `<cons32.h>` |
| --- | --- | --- |
| 8, resize | width in bits 7:0, height in bits 15:8 | `CONS32_EVENT_RESIZE` |
| 9, graphics | subtype in bits 7:0 (1 lent, 2 held, 3 returned), task id in bits 15:8, bit 16 when it ended because the save did not fit | `CONS32_EVENT_GRAPHICS` |

- `ConResize` queues one type-8 event, for the new size, on the console it resized: 40 × 10 is
  `08000A28`. [Lending the screen](#lending-the-screen) queues type 9 on the lender's console:
  `0900xx01` lent, `0900xx02` held and `0900xx03` returned, with the borrower's id in xx, and
  `0901xx03` for a borrower the hold ended because the save did not fit.
- They are queued for the console's foreground task as the FIFO's events are, and dropped in the
  same cases: a full queue, or no foreground task.
- `GetEvent` returns them. `GetChar` and `KeyAvail` skip them, as they skip key and pointer
  events, so a program that never reads events keeps working, clipped to its pane.
- `ConPush` refuses both types with -4: only the kernel sends them.

## Pixel consoles

| Call | Result |
| --- | --- |
| `I32 ConCreatePixels(I32 w, I32 h)` | A new pixel console with a zeroed w × h surface, owned by the caller; its id, -4 or -3 |
| `I32 ConSurface(I32 id, U8 **pixels, I32 *w, I32 *h)` | Stores the surface's address at pixels and its size at w and h; 0, -4 or -1 |
| `I32 ConDamage(I32 id, I32 x, I32 y, I32 w, I32 h)` | Merges a changed rectangle into the console's damage box; 0, -4 or -1 |
| `I32 ConDamageTake(I32 id, I32 *rect)` | Stores the box as x, y, w, h at rect and clears it; 1, 0 with no damage, -4 or -1 |

- **What a pixel console is.** A console of [kernel v5](kernel-v5.md#virtual-consoles), with its
  80 × 30 grid, input queue, foreground and inheritance, plus a surface of w × h bytes, one
  palette index per pixel, row-major with a stride of w. Text a program prints there goes to the
  grid, which `ConCells`, `ConCursor` and MCP still read, and which `ConShow` shows in text mode.
- **Sizes.** w is a multiple of 4 from 4 to 1024 and h is 1 to 768, else -4: 254, 1028 and a
  height of 769 are refused. `ConResize` of a pixel console returns -4.
- **Memory.** The surface is a pool run of its own, ⌈w × h / 4096⌉ pages, beside the grid's run:
  256 × 192 takes 12 pages and 1024 × 768 takes 192. `ConCreatePixels` returns -3, taking
  nothing, when either run does not fit or all 64 consoles exist. Its surface is zeroed before
  the call returns, 256 bytes at a time with interrupts off for each on its own.
- **Who may use a surface.** `ConSurface` and `ConDamage` succeed for the console's owner and for
  any task whose console it is, a task started on it after `ConChildren(id)` for one. Another
  task gets -1. An id that names no console, a text console and the system console give -4, and
  so does a pointer whose word is not in RAM. A NULL pointer gets nothing.
- **Id 0** names the caller's own console in `ConSurface`, `ConDamage` and `ConDamageTake`, as it
  does for `ConChildren`. `ConSurface(0, …)` therefore tells a program whether its console is a
  pixel console: 0 when it is, -4 for a text console. `ConDamageTake(0, …)` gives -1 or -4, since
  a task is never the owner of its own console. LIBGFX's
  [pane backend](libgfx-v2.md) finds its surface this way.
- **Damage.** Each console has one damage box, the union of the rectangles `ConDamage` marked
  since the last take. A rectangle is clipped to the surface first: it may start at a negative x
  or y, and one that misses the surface marks nothing. A negative w or h gives -4. Each call that
  marks something moves `ConChanged`. `ConDamage(id, 10, 10, 5, 5)` then
  `ConDamage(id, 20, 0, 4, 4)` leave the box x 10, y 0, w 14, h 15.
- **`ConDamageTake`** is the owner's alone; another task gets -1. It returns 1 and stores the box
  in the four words at rect, or returns 0, storing nothing, when there is no damage. A rect whose
  four words are not in RAM gives -4.
- **Freeing a surface in use.** `ConFree`, or the owner's end, frees a pixel console as a text
  console: its tasks move to the system console. Its surface, though, is given back only when
  the last task that was on the console when it was freed ends. Those tasks may keep writing
  the surface through the pointer `ConSurface` gave them and never write into reused memory.
  Only they are tracked: a task that got the pointer another way, and was not on the console at
  the free, has no such guarantee. `ConSurface` on the freed id gives -4, and `MemInfo` counts
  the surface as used until then. A surface no task was on is given back at once.
- **The console record** gives a pixel console kind 2 and its surface's address, size in bytes,
  width and height ([the console record](#the-console-record)); its width and height in cells
  there are the grid's.
- **Interrupts.** Each of the two pool runs is taken in a span of its own, which is
  [`PagesAlloc`](kernel-v2.md#page-pool)'s scan, as for `ConCreate`. The surface is zeroed in
  steps of 1,024 bytes, each a FILLW with interrupts off, and making and freeing a 1,024 × 768
  console takes about 2.0 million clocks, 0.13 s, with interrupts on between the steps
  ([perf log](../../docs/research/perf-log.md)). A free serves interrupts after its tasks have
  moved and after each run's free ([interrupt windows](#interrupt-windows)), so no span of
  `ConFree`, or of the task end that frees an orphan surface, keeps them off for more than about
  4,500 clocks.

## PaletteSet

| Call | Result |
| --- | --- |
| `I32 PaletteSet(I32 index, U32 rgb)` | Writes raster palette entry index, at `F0050000` + 4 × index, with rgb; 0, -4 or -1 |

- Entries 16 to 255 are shared by every pane and any task may set them.
- Entries 0 to 15 are the theme's: only the task that holds the
  [graphics claim](kernel-v1.md#graphics-device-ownership) may set them, and any other gets -1.
- An index outside 0 … 255 or an rgb above `FFFFFF` gives -4.
- The write takes effect at once, as any raster palette write
  ([peripherals v4](../devices/mmio-v4.md)). The graphics release does not restore the palette.

## Lending the screen

| Call | Result |
| --- | --- |
| `I32 GraphicsLend(I32 on)` | 1 lets another task's `GraphicsAcquire` borrow the caller's screen, 0 stops that; 0, -4, -1 or -7 |
| `I32 GraphicsResume(I32 task)` | Gives a borrower the caller lent to, and the [hold key](#the-hold-key) held, everything back and lends it the screen again; 0, -4, -5 or -6 |

This is ADR 0028 §3 with its Amendment 1. Ownership stays cooperative, as
[graphics device ownership](kernel-v1.md#graphics-device-ownership) is.

- **`GraphicsLend`.** Only the graphics owner may call it, and a borrower may not lend: -1. An
  `on` other than 0 or 1 gives -4. The setting lasts until the lender clears it or ends; a hold or
  a borrower's end leaves it set. `GraphicsLend(1)` also makes the kernel's save task, `HOLD`
  ([the hold key](#the-hold-key)), unless it runs already, and gives -7, lending nothing, when no
  task slot is free for it. HOLD therefore shows in `ps` and `task_list` while a screen is lent,
  borrowed or held. Making it is a `TaskSpawn`, whose steps end in
  [interrupt windows](#interrupt-windows): about 4,800 clocks with interrupts off at most
  (`make bench-console`).
- **Borrowing.** While the owner lends and no borrower has the screen, another task's
  `GraphicsAcquire` returns 0 instead of -6. Without lending it still returns -6. It also returns
  -6, changing nothing, while a graphics sequencer job drains, while a `GraphicsResume` restores
  a held borrower, and while another borrow is under way; the borrower tries again. The borrow:
  1. is reserved for the caller, so no other borrow, resume or hold can start, and ends the
     lender's graphics sequencer jobs ([the sequencer while lent](#the-sequencer-while-lent)),
     sleeping until they have drained. A lender that ends during that sleep takes the
     reservation with it: the call returns -6, and the caller's next `GraphicsAcquire` finds
     whoever owns the screen then, or nobody;
  2. keeps the lender's seven display registers, as any first claim keeps the console's;
  3. writes GRAPHICS_RELEASE, which cancels the lender's Blitter queue, Copper lists, buffered
     modes and pending flips, and writes 0 to BLIT_QUEUE_CONTROL;
  4. makes the borrower the owner, and sleeps until the Blitter is idle;
  5. gives the borrower its start (ADR 0028 A3): the reset region table, the glyph plane off,
     BLIT_MODE 0 (replace) and BLIT_QUEUE_CONTROL clear;
  6. shows the borrower's console, so its keys reach it, and queues `0900xx01`, lent, with the
     borrower's id in xx, on the lender's console.

  Until step 5 is done the hold key leaves the borrow alone.

  The lender stops touching the graphics hardware until it gets the screen back.
- **The borrower's end.** When the borrower exits, is killed or traps, the release of
  [graphics task end](#graphics-task-end) restores the lender's seven registers, the lender owns
  graphics again, its console is shown and `0900xx03`, returned, is queued for it.
- **The lender's end.** A lender that ends while lent leaves the borrower the owner until it
  ends; the release then restores the console's display, as at any owner's end, and nobody owns.
  A lender's end also ends every borrower it holds, with exit code -1, since nobody could resume
  it, and frees their saves.
- **A text console over the lender.** A borrow and a `GraphicsResume` first give the lender its
  display back ([console switching](#console-switching)), so what they keep is the lender's own.
- **`PaletteSet`.** Entries 0 to 15 stay the owner's: while the screen is lent the borrower may
  set them and the lender gets -1, and after a hold or the borrower's end the lender may again.
  A thread of the owner's program is no owner and gets -1, lent or not. The release does not
  restore the palette, so a lender sets its theme again after a held or returned event.
- **What the lender redraws.** The screen comes back with the lender's seven registers only. Its
  pixels, palettes, glyph cells, Copper lists and buffered modes are what the borrower left, so a
  lender redraws after `0900xx02` and `0900xx03`. A `GraphicsResume` writes the borrower's
  memories while the lender's mode and raster are still shown, for as long as the copy takes.
- **A lost event.** Type-9 events go to the foreground task of the lender's console and are
  dropped, as any posted event, when its queue is full or it has no foreground task. A lender
  that may miss one keeps the borrower's id from the lent event and asks `TaskInfo`: state 5
  means held (the screen is the lender's again), a free entry means the borrower ended, and
  `GraphicsAcquire` returning 0 means the lender owns graphics.

### The hold key

Ctrl+Alt+F12 is SDL scancode 69 pressed while a Ctrl key (224 or 228) and an Alt key (226 or
230) are down. While a borrower has the screen, the kernel takes the key and its release before
any queue, holds the borrower and gives the screen back to the lender. With no borrower it shows
the graphics console ([console switching](#console-switching)), and with no graphics owner at all
it reaches the shown console as any key does. A text console shown over the borrower is left
first, so what HOLD saves is the borrower's own display. The input routing cannot copy the
save, and making a task there would keep interrupts off for its whole set-up, so
`GraphicsLend(1)` makes a kernel task named `HOLD`, at system priority, and the key only readies
it: about 5,400 clocks with interrupts off, measured
by `make bench-console`. HOLD sleeps until a hold waits for it and ends once nothing is lent or
borrowed and no borrower is held: a held borrower keeps it, so that after `GraphicsLend(0)` and
a `GraphicsResume` the key still holds that borrower again. `TaskKill` refuses it with -4. It
starts on the lender's console, and takes that console's input only if the console has no
foreground task. For each hold, HOLD:

1. holds the borrower ([the held state](#the-held-state)) and, unless the borrower is a thread of
   the lender's own program, the other threads of its program. It walks the task table four
   entries at a step, each step with interrupts off on its own, so tasks it has not reached yet
   may still run between steps;
2. waits, 10 ms at a time, before it holds a task that is inside a file call, so a held task
   never keeps the file system lock, and walks the table again if any task was made during the
   walk, so a thread started meanwhile is held too;
3. ends their graphics and sound sequencer jobs, and silences sound as task end does, freeing
   the sound claim. A `SoundWait` of the task that held the claim returns -6 once that task is
   resumed, since a silenced channel raises no sound interrupt;
4. keeps the [register words](#the-save-list), then writes GRAPHICS_RELEASE, which cancels the
   borrower's Blitter queue, and 0 to BLIT_QUEUE_CONTROL;
5. waits for the Blitter to go idle, for any graphics sequencer job to drain, for a vertical blank
   and for any scene render. The drain wait has no bound: an ended job drains once its STOP and
   any Blitter entry it started have retired, which the Blitter's own bound limits, and no copy
   may start while a job can still write;
6. takes a pool run for each memory of the save list, each under the lock on its own, and copies
   it;
7. restores the lender's seven display registers with the release, makes the lender the owner,
   shows its console and queues `0900xx02`, held.

The key does nothing more while the borrow is still under way, while HOLD saves that borrower,
when the lender has ended, or when four borrowers are already held.

- **If the save does not fit.** When the pool has no run for one of the memories, HOLD frees the
  runs it took, ends the borrower with exit code -1, and its end gives the lender the screen
  with `0901xx03`: returned, with bit 16 set. The user asked to leave, and without the save
  ending is the only safe way out.
- **If a device refuses words.** A step a device still refuses after 8 frames, a buffered mode
  that never becomes active or a flip that is never published loses words. A save that lost any
  ends the borrower the same way, with `0901xx03`.
- **A borrower that ends during the save** returns the screen at its end, as above, and HOLD
  drops the save. Killing a held borrower frees its save at once, and the other tasks of its hold
  run on. A lender that ends during the save leaves HOLD to end the borrower once it is done,
  if HOLD has begun the save. A lender that ends while HOLD still holds the group's tasks, before
  step 4, ends the hold with no save: the tasks held so far run on, and the borrower keeps the
  screen, as after any lender's end.
- **A slow drain.** If the wait of step 5 lasts a second, the kernel prints one line,
  `graphics: a sequencer job has not drained in 1000 ms; still waiting`, on the console of the
  task that waits (HOLD's, or the caller's in a borrow or a `GraphicsResume`), and waits on.
- **Timing.** A save of both pages is about 2.2 MiB; ADR 0028 records the measured save and
  restore times. The copies run in MOVEW steps of 256 words, each under the lock, with
  interrupts on between steps: about 3,100 clocks a step, and up to about 6,000 when an
  interrupt that came during the step is served as it ends. A borrower's end checks the same
  lock, so no step writes after the screen has gone back to the lender. The steps that hold the
  hold's tasks, and those that let them go and free the save when a hold ends, stay under
  5,100 clocks with a program of eight threads. The longest span with interrupts off in a save
  is a pool run's take, about 4,500 clocks, and up to about 7,000 with a tick served as it
  ends, since the pool scan skips whole words of the page map: its cost grows with the number of
  free runs, not with the pool's size. Killing a held borrower of eight threads frees its save with
  [interrupt windows](#interrupt-windows) between the steps, about 5,200 clocks at most. All are
  measured by `make bench-console`.

### The held state

A held task is in task-table state 5, `held`, which `TaskInfo` copies, SHELL's `ps` shows and
MCP `task_list` names. It is on no ready queue and no sleep list, so it does not run. It keeps
the state it is to resume in: ready, sleeping until its wake tick, or blocked. A wake that comes
while it is held, from input, a frame, the Blitter, a pipe, a sequencer job or a task it waits
for, only makes it ready to resume, so no wake is lost. A `SoundWait` of the hold's claimant
returns -6 when it resumes (step 3 of [the hold key](#the-hold-key)). A new `SoundWait` after
`GraphicsResume` waits as before only if the claim was given back, which `GraphicsResume` does
when no other task has taken the sound claim meanwhile; otherwise it returns -6 until the
program calls `SoundAcquire`. A sleep that ended during the hold ends at
the next tick after it. `TaskKill` ends a held task as any other.

### GraphicsResume

`GraphicsResume(task)` returns -4 unless task has a hold whose lender is the caller, and -6,
changing nothing, while HOLD still saves it, while the caller is not the owner because a borrower
has the screen, while a borrow is under way, or while a graphics sequencer job drains. A lender
that sees state 5 before the held event can therefore try again. Otherwise, in the caller's own
time:

1. it ends the caller's graphics sequencer jobs, keeps the caller's seven display registers for
   the borrower's later return, and writes GRAPHICS_RELEASE and BLIT_QUEUE_CONTROL 0;
2. it waits as HOLD does in step 5, and copies every memory back, with device refusals flagged
   for the call, so a refused step, such as a Copper bank before the vertical blank that frees
   it, is tried again a frame later instead of trapping the caller;
3. it writes the register words back, and asks again for a flip that was pending at the hold;
4. the borrower owns graphics and is shown, the sound claim goes back to the task of its
   program that held it, unless that task has ended or another task has taken the claim, and
   `0900xx01`, lent, is queued for the caller;
5. the hold's tasks run again, let go four task-table entries at a step, and the save's runs go
   back to the pool, before the call returns.

A borrower that is killed during the copy leaves the caller its display back, and the call -4;
the step that sees the kill writes nothing. A copy that lost words, as for the save, gives -5:
the caller gets its display back, the borrower stays held with its save, and the caller may try
again or kill it.

### The save list

On a V2 machine nothing is saved: see [kernel v9](kernel-v9.md#the-hold).

ADR 0028 §3 with Amendment 1 §A3, all that a borrower can write:

| Memory | Address | Bytes |
| --- | --- | --- |
| Tile RAM | `F0200000` | 262,144 |
| Both maps | `F0240000` | 65,536 |
| Sprite RAM and the scene palette | `F0250000` | 9,216 |
| The scene and display Copper banks | `F0254000` | 32,768 |
| Graphics scratch | `F0260000` | 262,144 |
| Glyph map | `F02A0000` | 49,152 |
| Glyph RAM | `F02B0000` | 32,768 |
| Raster palette | `F0050000` | 1,024 |
| Region table | `F005C200` | 256 |
| 1024 × 768 pages | `F0100000` | 786,432 each |

- **The pages.** A borrower in direct mode has written the direct store, and one page is saved.
  One that asked for 1024 × 768 buffering owns both private pages, of which the CPU window maps
  only the draw page ([buffered rasters](../devices/mmio-v5.md#buffered-rasters)): HOLD turns
  buffering on, copies the draw page, flips and copies the page that was in front. The restore
  writes the front page's bytes, flips, and writes the draw page's, so the program finds both as
  it left them, whichever physical page each now is.
- **The register words**, kept before the release: SCENE_SIZE, BACKDROP, the background control,
  scroll, matrix and reference registers, the five presentation registers, GLYPH_CONTROL,
  GLYPH_FONT and GLYPH_ORIGIN, the Blitter's argument registers, BLIT_MODE, BLIT_END_XY and
  BLIT_QUEUE_CONTROL, both Copper selects, MODE, RASTER, RASTER_BUFFER_CONTROL and the pending
  flips of RASTER_BUFFER_STATUS. BLIT_QUEUE is not written back: the hold cancelled the queue.
- **Not saved.** The 640 × 480 raster's stores, which the GUI does not use; a borrower that draws
  there finds the lender's pixels on resume. Text RAM and Font RAM, which the kernel keeps as a
  copy of the shown console. The direct 1024 × 768 store of a buffered borrower, which it cannot
  see while buffered. Sound registers: the hold silences sound as task end does.
- **Work in flight.** A Blitter queue that waits or runs at the hold is cancelled, and nothing
  re-arms it on resume: a program finds its frame as far as the queue had drawn it, and redraws.
  A pending flip is asked for again.

### The sequencer while lent

[Kernel v7](kernel-v7.md) sequencer jobs with graphics authority write device registers, so
lending stops them where the claim changes hands (G1 rulings R13 and R16):

- **At a borrow** the lender's jobs with graphics authority end, as `SeqClose` ends them, unless
  the borrow returns -6 first.
- **At a hold** the jobs of every held task with graphics or sound authority end the same way,
  and HOLD waits until they have drained before it saves. They are ended, not held: a running
  list cannot be paused and later continued. A `SeqWait` on one wakes, and once the task runs
  again `SeqWait`, `SeqStatus` and the other calls on its handle return -4; the program opens
  new jobs. This -4 from a handle that worked before is how a program learns that it was held:
  the kernel sends a held program no event. LIBGFX's admission job reports a conflict if a hold
  ends it during admission. A job that `SeqOpen` is still preparing has written nothing and is
  left to finish.
  Jobs with neither authority run on.
- **At `GraphicsResume`** the caller's jobs with graphics authority end, as at a borrow, unless
  the call returns -6 first.
- **What a job could leave behind** is in the save list or ends with it: a graphics job reaches
  the memories and registers above through COPY and MOVE, the staging alias holds only
  presentation, glyph, region and scene palette words, which the hold reads as working words, and
  a job's stage reservation and scratch claim end with the job and the release.

## Console switching

ADR 0028 Amendment 1 §A1. It replaces [kernel v5's rescue key](kernel-v5.md#console-input), whose
"changes neither the display mode nor graphics ownership" no longer holds over a graphics owner.
The keys are SDL scancodes pressed while a Ctrl key (224 or 228) and an Alt key (226 or 230) are
down. The kernel takes the key and its release before any queue; the Ctrl and Alt events are
queued as usual.

| Key | Scancode | Effect |
| --- | --- | --- |
| Ctrl+Alt+F1 to F9 | 58 to 66 | Shows console 1 to 9 in text mode. A console that does not exist changes nothing |
| Ctrl+Alt+F10, F11 | 67, 68 | Reserved: they reach the shown console as any key does |
| Ctrl+Alt+F12 | 69 | Shows the graphics console, and holds a borrower ([the hold key](#the-hold-key)) |

- **Without a graphics owner,** as in a text-only session, Ctrl+Alt+F1 to F9 only show the
  console, as the rescue key showed console 1, and Ctrl+Alt+F12 is not taken. SHELL sees no
  difference.
- **A text console over graphics.** While a task holds the
  [graphics claim](kernel-v1.md#graphics-device-ownership), the first of the keys F1 to F9 keeps
  the owner's MODE, RASTER and raster palette entries 0 to 15, sets RASTER 0 and MODE 1 and loads
  entries 0 to 15 with the [text palette](kernel-v1.md#boot). In raster 0 the opaque text plane
  hides the raster, the scene window and the glyph plane, and text takes its colours from the
  working palette, which the display Copper does not override
  ([peripherals v4](../devices/mmio-v4.md#presentation-and-composition),
  [v5](../devices/mmio-v5.md#display-targets), [v10](../devices/mmio-v10.md)). So the owner's
  glyph plane, region table, Copper selects, presentation registers and every graphics memory
  stay as they are, and the owner keeps running and drawing, unseen. The later keys F1 to F9 only
  show another console.
- **The owner's sequencer jobs (ruling G1-R20).** A graphics sequencer job that draws on a raster
  page, or holds the glyph plane, refuses any change of RASTER, and the rescue key must always
  work. So the first key over graphics ends the owner's jobs with graphics authority, as a borrow
  does ([the sequencer while lent](#the-sequencer-while-lent)): their handles give -4. Until
  Ctrl+Alt+F12, `SeqOpen` refuses the owner any new job with graphics authority with -6, so
  nothing can refuse the RASTER write that gives the display back. Ended jobs do not continue:
  after Ctrl+Alt+F12 the owner opens new ones, as after a hold.
- **In steps.** The key itself only ends the jobs. The timer tick then keeps the display and
  enters text mode, once the ended jobs have drained (a STOPped job retires within its Blitter
  entry's bound), and the next tick shows the console. A key for another text console while text
  is shown only asks the next tick to show it. Ctrl+Alt+F12 writes the display back and
  holds a borrower in the key, and the next tick shows the owner's console. A step whose owner
  is no longer the graphics owner by then is dropped. So each piece keeps interrupts off on its
  own, in the key or in a tick, and the switch takes one to a few ticks of 10 ms.
- **Ctrl+Alt+F12** writes MODE, RASTER and the 16 entries back, holds a borrower if one has the
  screen, and lets the owner start graphics jobs again; its console is shown at the next tick.
  MODE and RASTER are written back only while they still hold text mode, so an owner that wrote them
  itself meanwhile keeps its own values.
- **What the owner sees.** Nothing tells it: the switch is the user's, and the owner's register
  reads show raster 0 and MODE 1 meanwhile. LIBGFX's routing checks then report a conflict for
  flips and presents until the display is back. `PaletteSet` of entries 0 to 15 by the owner
  goes to the kept entries, which Ctrl+Alt+F12 writes, and returns 0; the owner's own stores to
  those entries, MODE or RASTER do reach the screen.
- **A refused RASTER.** The writes are made with refusals flagged, never trapping. Entering text
  waits, a tick at a time, until RASTER is taken. While text is shown no job of the owner can
  refuse it; should the write back still be refused, Ctrl+Alt+F12 changes nothing and may be
  pressed again, and a borrow or a `GraphicsResume` returns -6, changing nothing.
- **While the screen changes hands** — a borrow before it gives the borrower its start, a hold
  that saves and a `GraphicsResume` that restores — the keys F1 to F9 change nothing over
  graphics. A borrow and a `GraphicsResume` first give the owner its display back, and an
  owner's end forgets the kept display, so the release writes the next one and entries 0 to 15
  keep the text palette.
- **The view.** A console shown by one of these keys that is larger than 80 × 30 shows its
  bottom-left 80 × 30, rows `h − 30` to `h − 1`, where its newest output is. Cell writes, the
  cursor, scrolls and resizes follow that view while it is shown, and a cursor above it is not
  displayed. `ConShow`, and every other show, keeps the top-left view of kernel v5. A pixel
  console shows its text grid.
- **Timing.** `make bench-console` measures each key over graphics, with Ctrl, Alt and the key
  drained in one interrupt and the ticks that follow, for the owner on a console of its own, as a
  GUI is: at most about 5,400 clocks with interrupts off for Ctrl+Alt+F1 and for Ctrl+Alt+F12,
  about 6,100 for Ctrl+Alt+F1 over a borrower, about 6,400 for Ctrl+Alt+F12 over it and about
  4,500 for a key from one text console to another. Doing the whole switch in the key measured up
  to 10,945 (GUI G1 Task 6 fix round 1, perf-log). Without a graphics owner a key shows its
  console at the next tick too (ruling G1-R28), and the FIFO's events after the key go to the
  console it is to show, as when the key showed it at once: the key about 4,600. A graphics
  owner that takes the screen before that tick drops the show, and the events already routed
  stay in the queue of the console that was to be shown.
- **A show in two ticks (ruling G1-R28).** The tick that shows a console different from the shown
  one takes the old console off the screen at once, but leaves its record entry and cursor
  addresses to the next tick, which takes no other step of a key. A host that stops the machine
  between the two ticks reads both entries as shown.

## The scene lease

| Call | Result |
| --- | --- |
| `I32 SceneLease(I32 task)` | Lends the scene engine to `task`; 0, -1, -4 or -6 |
| `I32 SceneReturn(void)` | Gives it back from the lessee; 0 or -1 |
| `I32 SceneLessee(void)` | The lessee's task id, or 0 while no lease is held |

ADR 0028 Amendment 1 §A4: the scene engine renders a scene of up to 640 × 480 and composition
places it anywhere on the raster, so a game can run in a pane while the graphics owner, the GUI,
keeps the screen. The lease is cooperative, as [graphics device
ownership](kernel-v1.md#graphics-device-ownership) is: [LIBGFX](libgfx-v2.md#scene-sessions)
checks it, and the kernel records it so that task end and changes of ownership return it. At
most one lease is held at a time.

- **What the lessee owns:** the scene registers (SCENE_SIZE, BACKDROP, the background registers),
  tile RAM, both maps, the sprite table, the scene palette, the scene Copper banks and its
  select, and SUBMIT.
- **What the owner keeps:** the raster and its palette, the presentation registers
  (PRESENT_CONTROL, PRESENT_ORIGIN, the clip and PRESENT_KEY, which place the scene in its pane),
  the display Copper, the glyph plane, the region table and the Blitter (*ruling*: the lessee
  gets no Blitter in version 1, and moves tiles with MOVER and MOVEK through the CPU).
- **`SceneLease`.** Only the graphics owner may call it, a borrower while it borrows included:
  -1 otherwise. A `task` that is out of range or free, the caller itself, or the save task
  `HOLD` gives -4. While a lease is held, and while the screen changes hands (a borrow before it
  gives the borrower its start, a hold that saves, a `GraphicsResume` that restores), it gives
  -6, changing nothing. It also gives -6 while a started prepared graphics job is active or
  draining. A thread of the owner's own program may hold the lease, but LIBGFX keeps one session
  per program, so only a task of another program can open a scene session on it.
- **`SceneReturn`.** The lessee gives the lease back: 0. Any other caller, the owner included,
  gets -1. A second call by the former lessee gets -1.
- **`SceneLessee`.** Reads one word without the lock, so it may be called with interrupts off:
  LIBGFX checks the lease and writes the scene in one span with interrupts off, which no return
  can split. That holds on one CPU; a kernel with more than one would need the check under a
  lock the return takes too.
- **A return writes no register.** The owner gets the scene engine as the lessee left it: the
  scene it last published stays presented in the pane, through the owner's presentation
  registers, until the owner changes them or submits another scene (Review Focus 7). A render
  that is still busy publishes as usual.

**When the lease returns.** The kernel ends the lease, without an event, in each of these cases.
After a return, the lessee's LIBGFX session reports `CONS32_DEVICE_CONFLICT` for its scene calls,
and the owner's scene calls work again.

| Case | The lease |
| --- | --- |
| The lessee calls `SceneReturn` | Returns |
| The lessee ends: exit, `TaskKill` or a trap | Returns at its [task end](#graphics-task-end) |
| The owner ends while it leases, a borrower that leased included | Returns at its task end, before the release of graphics task end |
| A borrow of the owner's screen ([lending the screen](#lending-the-screen)) | Returns when the borrow is reserved, before the lender's jobs end: the borrower gets the whole device, the scene engine too |
| A borrower that leased is held by the hold key | Returns when `HOLD` begins the hold, before the save copies the scene |
| The owner's `GraphicsResume` of a held borrower | Returns as the restore starts, unless the call gives -4 or -6 first, since the restore rewrites the scene |
| Any other change of the graphics owner | Returns: the lessor is always the graphics owner |
| A text console shown over the owner ([console switching](#console-switching)) | Is kept: the owner keeps its authority and runs on unseen (ruling G1-R19), and so does the lessee. The switch keeps only MODE, RASTER and palette entries 0 to 15, none of them the lessee's |
| `GraphicsLend(1)` or `GraphicsLend(0)` alone | Is kept: lending changes no authority until a borrow |
| The lessee's `gfx_close` | Is kept: the session ends and the lease stays until `SceneReturn` or the lessee's end |
| The owner's own LIBGFX `gfx_open` or `gfx_close` | Is kept: the owner keeps the claim. Its GRAPHICS_RELEASE write clears both working Copper selects ([peripherals v5](../devices/mmio-v5.md)), so while a lease is held LIBGFX writes the scene select back in the same span with interrupts off, and the lessee's scene Copper stays selected for its next SUBMIT. Nothing else that write clears is the lessee's. A program that writes GRAPHICS_RELEASE itself keeps the select the same way |

**The sequencer.** A [kernel v7](kernel-v7.md) job with graphics authority needs the graphics
claim, so `SeqOpen` gives a lessee that is not the owner -1 for one, as for any other task:
mmio-v12 has no authority for the scene alone. A lessee therefore has no graphics jobs, and a
return has none to end. The owner's jobs admitted through `SeqOpen` run on through a lease.
The owner keeps those jobs off the lessee's scene targets. Prepared graphics jobs use a separate
rule. The owner waits for completion or closes an active job and retries the lease once it has
drained. Staged reservations and terminal jobs permit a lease, and `SeqStartGraphics` returns
-6 during the lease. The keys F1 to F9 end the owner's graphics jobs as they always do
(ruling G1-R20) and leave the lease alone.

**Timing.** `SceneLease` checks at most four sequencer channels with interrupts off and without
waiting for a job. `SceneReturn` and each return keep interrupts off for a few compares and stores.
These paths stay within the 8,295-clock interrupt-mask limit. `SceneLessee` reads the lessee
without masking interrupts.

## DiskFree

| Call | Result |
| --- | --- |
| `U32 DiskFree(void)` | The free data clusters of 512 bytes each, 0 with no mounted disk |

It reads the count the [allocation table](../disk/fat-v1.md#allocation-table) keeps, without the
file system lock, so a call during another task's file call sees the count before or after that
call's change. A 1,500-byte `FileWrite` takes 3 clusters, and `FileDelete` gives them back.

## The console record

Info-block word 18, at byte offset 72 of the [info block](kernel-v2.md#info-block), holds the
address of the console record, for the MCP host (ADR 0028 §5). A kernel before this one leaves the
word 0. The record lives in kernel RAM, so a host reads and writes it through RAM alone; it adds
nothing to the snapshot or the C ABI. All fields are little-endian 32-bit words.

| Byte offset | Field |
| --- | --- |
| 0 | version, 1 |
| 4 | entry count, 64 |
| 8 | entry size in bytes, 56 |
| 12 | 64 entries, one per console id, the entry of id n at 12 + 56 × (n − 1) |
| 3,596 | the request slot, 84 bytes |

Each entry, by byte offset within it:

| Offset | Field |
| --- | --- |
| 0 | kind: 0 free, 1 text, 2 pixel ([pixel consoles](#pixel-consoles)) |
| 4 | owner: the task that made it with `ConCreate`, FFFFFFFF for none (the system console) |
| 8, 12 | width and height in cells |
| 16 | grid address: width × height cells of a CP437 byte and an attribute byte, rows in ring order |
| 20 | live address: three consecutive words in the kernel's console object, the ring top (the grid row that holds console row 0, [v5 grid](kernel-v5.md#virtual-consoles)), the cursor column and the cursor row |
| 24 | change counter address: one word in the console object, the counter `ConChanged` gives |
| 28 | shown: 1 for the console on the screen, else 0 |
| 32, 36 | a pixel console's surface address and its size in bytes, w × h; 0 for a text console |
| 40, 44 | a pixel console's surface width and height in pixels; 0 for a text console |
| 48 | serial: which console made in this slot since boot, so a console freed and made again at the same id has another |
| 52 | sequence |

- **Free entries** are all zero but for the sequence, their two addresses included. A console that
  `ConCreate` is still blanking is free here until it is ready.
- **Writing an entry.** The kernel makes the sequence odd before it changes the first of the
  console's fields that the entry describes, its live fields included, and even again once the
  entry holds them all, so it moves by 2 on every update. A resize opens the entry before it
  changes the grid, size, ring top and cursor, and closes it after; a free opens it before the
  console's id is cleared. A host that finds a sequence odd stopped the machine inside such a
  change, so the entry and the live fields may disagree: it refuses the record and runs a few
  clocks before reading again. MCP's console tools give a tool error then.
- **When it is written.** When a console is made ready, its surface included, or freed, when the
  shown console changes and when `ConResize` swaps: the fields that change rarely. Nothing is
  written as a console is printed on.
- **The live fields.** The ring top, the cursor and the change counter move with every printed
  character, so the entry gives their addresses instead of their values. The console object does
  not move while the console exists, so the addresses hold until the entry is freed. The host
  reads them only while the machine is stopped between run calls, so the words it reads belong to
  one instant, and the top it reads matches the grid it reads.
- **Version 1** fixes this layout: the live address names the top, column and row words in that
  order, and the change counter address its one word. A kernel that moves them changes the version.

### The request slot

| Offset | Field |
| --- | --- |
| 0 | sequence |
| 4 | done |
| 8 | console id |
| 12 | count: the host's events, 1 to 16; the kernel's result once done |
| 16 | serial: the entry's serial when the host read it |
| 20 | events, 16 words |

- **The host** writes the slot only while the machine is stopped, and only when done equals the
  sequence: the id, the count, the serial and the events first, then the sequence, as done + 1.
  It then runs the machine until done equals the sequence again. This makes the record writable by
  the host, the one exception to ADR 0011's read-only records (ADR 0028 §5).
- **The kernel**, on each timer tick, compares the sequence with done, and works on a request
  whose sequence differs from done. It pushes the first count events, at most 16, in order with
  `ConPush`'s rules: only key, character and pointer types, and each queued for the console's
  foreground task, or dropped with a full queue or no foreground task. It pushes at most 4 a
  tick, so a request of 16 takes 4 ticks. It stops at the first event refused. It does not check
  the owner, as the host is not a task. It then stores the number pushed in count, or FFFFFFFC (-4)
  for an id that names no console or a console whose serial is not the request's, one made at that
  id since the host read the record. Last it sets done to the sequence. A console freed during the
  request ends it with the number pushed until then.
- A request of up to 4 events costs one tick, and one of 16 four. MCP `console_send` splits
  longer text into requests of 16 and stops at the first that pushed fewer than it asked.
- **Interrupts.** A tick that services a request pushes up to 4 events with interrupts off, and
  may keep them off for up to about 13,042 clocks (measured with 4 pushes that each wake a
  reader, [perf log](../../docs/research/perf-log.md)). This happens only while an MCP host is
  sending, when the host runs the machine in steps and no real-time guarantee holds. It is the
  one exception to the 8,295-clock limit on spans with interrupts off; a tick with no request
  waiting adds one compare and stays inside the limit.

## Interrupt windows

ADR 0028 Amendment 1 bounds every span with interrupts off at 8,295 clocks. A task's end walks
the task table, the consoles and the task's page runs several times, about 36,000 clocks, and
making a task, freeing a console and dropping a hold walk them too, so these keep the kernel lock
throughout but open a window between their steps: interrupts are turned on for one instruction,
the pending ones are served, and the step goes on. No task switch happens in a window, so no
other task sees the work half done: a switch that an interrupt asks for, or a slice that ends,
is made when the operation lets the lock go, or earlier at its own preemption check. What the
handlers see between steps is consistent, as between two lock spans. In particular:

- **A task's end.** The task leaves the scheduler, every wait list and its sound and graphics
  first, and is marked ending, so a wake that an interrupt brings it in a later window is
  dropped. Then come its program's unload, its page runs, its consoles and surfaces, its input,
  its entry and its waiters, each followed by a window. Its waiters wake, and its id is free, at
  the end as before; results, exit codes and the order of events do not change.
- **Making a task.** `TaskSpawn`, a program's start and HOLD's making open a window after the
  owner walk, after the heap's pool scan and after the entry is filled, while the entry is still
  free. A program's exports, its task's making and its start, which
  [kernel v1](kernel-v1.md#programs) puts together with interrupts off, stay together
  under the lock with no other task between them.
- **Freeing a console.** `ConFree` and a task end's console frees move the console's tasks 16
  table entries a step while the console is still open, so every task is on a live console in
  each window, then close it and free its runs, a window after each.
- **A trapped task.** The trap handler writes the crash record, then starts the task afresh on
  its own stack slot, as a trap guard's recovery does. The record's backtrace finds the program
  that holds each word it scans with the owner walk, which opens a window halfway, so interrupts
  may be served on the trap stack while the record is written; no task switch happens there. There the task prints its `TRAP` line as
  any `Print` does and ends as `TaskKill` ends it, with windows. The task restarts with
  interrupts on, and the line is printed as any `Print` is, so tasks of higher priority, and of
  the same priority once its slice ends, may run between the trap and the end; the trapped task
  runs no code of its own in between. A line written to a pipe that is full blocks until the pipe
  is read, without bound, and until the end the task keeps its graphics, its sound claim, a lend
  or a lease. A trapped borrower holding the screen this way is still rescued by Ctrl+Alt+F12,
  whose hold holds it. A fault in the line restarts the end once more, with no line, and a trap
  inside the end itself, once the task is marked ending, panics the kernel: the release is half
  done, and a second one would free what it freed twice. A trap in the second or third window of
  a task's making ends the caller as any trap does, and the half-made task's pool runs go back at
  the caller's end. If the trapped task is HOLD, its holds are dropped: their tasks run on, the
  borrower keeps the screen, and the next `GraphicsLend(1)` makes HOLD again.
- **No window** is opened in boot or inside the interrupt handler. A trap inside a window's
  interrupt leaves no window open.
- **Input (ruling G1-R28).** The FIFO's events are routed in order, about 750 clocks each, and
  up to about 2,900 for a console key over a borrower (Ctrl+Alt+F12 readies HOLD). The
  FIFO is a level source and `IRET` and `EI` set IE before their boundary check, so a handler that
  left events behind would be entered again before any instruction ran with interrupts on, and
  its drains would make one span. So while events remain the kernel masks the FIFO's interrupt.
  The handler drains within a budget of its own span: it starts an event only while the span has
  run under 2,500 clocks (4,000 at the end of a handler that has served the timer tick, which no
  other tick can follow), so a tick served straight after it still fits, a console key started
  last included (bench phases 42 and 43 measure that case). A handler entered as a lock span or
  a window ends drains nothing, since that span's length is not known: the lock's
  end then unmasks the FIFO with interrupts on, and its handler drains in a span of its own,
  however soon after the last handler it comes; it goes on round by round while a round moves
  an event, so the idle task sleeps once none does. So do the idle task and the end of every
  handler, the timer tick's included. A task switched back into a lock span stays marked as in
  one, so the handler served as it lets the lock go drains nothing either. `GetChar`,
  `GetEvent`, `KeyAvail` and `EventAvail` drain 4 at a time, with a window between, until their
  console has what they ask for or the FIFO is empty. The order of events and the console each
  reaches are as before, and the kernel drops none. The FIFO itself still drops events that come
  while it holds 32 ([peripherals v2](../devices/mmio-v2.md#character-input-events)): while a
  task computes without calling the kernel, the handlers' ends move only a few events a tick, a
  few hundred a second, so a host must not send more. The desktop queues the pointer motions and each
  controller axis's motions of one poll as their last, so a fast mouse or a noisy stick cannot
  crowd keys and buttons out of the FIFO, and MCP's `console_type` refuses text that does not fit.

`make bench-console` measures the longest span of each: a task end about 4,300 clocks, a held
borrower of eight threads about 4,400, a task end that frees an orphan surface about 4,300,
`GraphicsLend(1)`, which makes HOLD, about 4,500, a trapped task's end about 4,800 and a page
run's take about 4,500. A tick that is served as such a step ends counts as part of its span
(ruling G1-R23). It adds about 2,000, and up to about 4,000 when it shows a console, which the
tick after a console key does. The bench lands ticks on purpose straight after the console write
steps and a borrow's steps (phases 30 to 36, with a tick that shows another console in 35 and the
tick after it in 36), and in the input FIFO's drains (phases 37 to 39), whose runs and steps are
sized for it. `Print`,
`cons32_print`, `cons32_vprint` and `cons32_puts` write runs of at most 16 characters with
interrupts off, not the 32 of [kernel v5](kernel-v5.md#console-output), so another task's output
may come between any 16; a borrow takes four steps with a window between them. The
longest chained span it measures is 6,725 clocks, a `Print` run with six events and a show tick
landed (phase 41), and the longest span 6,798, a Ctrl+Alt+F12 over a borrower late in a FIFO
burst with a tick landed (phase 42) (gui-g1 after merging main at eb91095, perf-log), under the
8,295-clock limit.

## Exports

`BlitWait` follows `ConPointer`, the last of the [v5 exports](kernel-v5.md#exports), so no earlier
shim moves. The sequencer exports of [kernel v7](kernel-v7.md) follow it in the native v6 kernel,
then `KernelRelease` and the pipe exports that [kernel v5](kernel-v5.md#exports) lists as later
exports, up to `PipeOutput`, and then v7's `SeqStopStatus`. The GUI calls of this interface come
after `SeqStopStatus`, so none of those shims moves either: `DiskFree`, `ConResize` and
`ConCursor`, then `ConCreatePixels`, `ConSurface`, `ConDamage`, `ConDamageTake`, `PaletteSet`,
`GraphicsLend`, `GraphicsResume`,
`SceneLease`, `SceneReturn` and `SceneLessee`, in that order. `ConRows` is the last v6 export,
after v7's `SeqPrepareGraphics` and `SeqStartGraphics`, and [kernel v8](kernel-v8.md)'s
`PipeOutputAttached` follows it. Their prototypes are in `<kernel.h>`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
