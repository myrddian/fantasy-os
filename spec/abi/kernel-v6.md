# CONS-32 kernel ABI v6

Kernel ABI v6 adds the kernel side of the glyph plane and Blitter signalling of
[ADR 0030](../../docs/adr/0030-glyph-plane.md) and [peripherals v10](../devices/mmio-v10.md) to
the [native v6 kernel](packed-native-v6.md), `build/kernel.c32n`, and the kernel support of the
GUI session ([ADR 0028](../../docs/adr/0028-gui-session-support.md), with its Amendment 1). It
otherwise keeps the [kernel v5 ABI](kernel-v5.md): its export shims, the info-block version, the
task-table format and the virtual consoles are unchanged, and the calls below only add to them.
[Kernel ABI v5](kernel-v5.md) · [Graphics device ownership](kernel-v1.md#graphics-device-ownership) ·
[Interrupt and wait ordering](kernel-v4.md#interrupt-and-wait-ordering) ·
[Blitter signalling](../devices/mmio-v10.md#blitter-signalling)

## BlitWait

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
  7 rises once, and `BlitWait` sleepers wake as for any queue end. A program that exits right after
  `gfx_queue_submit(CONS32_GFX_AT_VBLANK)` therefore leaves no work behind.
- **The region table.** The kernel writes the reset table, region 0 the 1024 × 768 identity and
  regions 1–15 zero, so the next owner starts with a plain raster. `GraphicsAcquire` does not save
  the table. The lend save of ADR 0028 will add it.
- **The vertical-blank bit.** The kernel writes 0 to BLIT_QUEUE_CONTROL, so the next owner's
  first queue starts at once unless it sets the one-shot bit itself.
- BLIT_MODE and the other queue registers keep their values. LIBGFX writes BLIT_MODE before each
  START, and a queue's descriptors carry their own, so the next owner is not affected by a stale
  mode. A program that drives the registers itself sets BLIT_MODE before its first START.

The screen lending of [ADR 0028](../../docs/adr/0028-gui-session-support.md) is not part of this
kernel. When it is added, its save of the lender's screen includes the glyph map and glyph RAM.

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
  -6 (busy) when writes the resize cannot pause failed all 8 of its passes (below): the console
  is then unchanged in the same way, its spare run freed, no resize event queued and its writers
  let go, and the caller may try again.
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

## Console events

The kernel queues two event types of its own on a console, beside the
[FIFO's](kernel-v5.md#console-input):

| Type | Bits | `<cons32.h>` |
| --- | --- | --- |
| 8, resize | width in bits 7:0, height in bits 15:8 | `CONS32_EVENT_RESIZE` |
| 9, graphics | subtype in bits 7:0 (1 lent, 2 held, 3 returned), task id in bits 15:8, bit 16 when it ended because the save did not fit | `CONS32_EVENT_GRAPHICS` |

- `ConResize` queues one type-8 event, for the new size, on the console it resized: 40 × 10 is
  `08000A28`. Type 9 belongs to the screen lending of ADR 0028 §3 and is reserved until then.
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
  [`PagesAlloc`](kernel-v2.md#page-pool)'s scan, as for `ConCreate`. Making a 1,024 × 768
  console takes about 11.8 million clocks, 0.74 s, nearly all of it zeroing, with interrupts on
  between the steps ([perf log](../../docs/research/perf-log.md)).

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
  sequence: the id, the count, the serial and the events first, then the sequence, as done + 1. It then runs
  the machine until done equals the sequence again. This makes the record writable by the host,
  the one exception to ADR 0011's read-only records (ADR 0028 §5).
- **The kernel**, on each timer tick, compares the sequence with done, and works on a request
  whose sequence differs from done. It pushes the first count events, at most 16, in order with
  `ConPush`'s rules: only key, character and pointer types, and each queued for the console's
  foreground task, or dropped with a full queue or no foreground task. It pushes at most 4 a
  tick, so a request of 16 takes 4 ticks. It stops at the first event refused. It does not check the owner, as the host is not
  a task. It then stores the number pushed in count, or FFFFFFFC (-4) for an id that names no
  console or a console whose serial is not the request's, one made at that id since the host
  read the record. Last it sets done to the sequence. A console freed during the request ends it
  with the number pushed until then.
- A request of up to 4 events costs one tick, and one of 16 four. MCP `console_send` splits
  longer text into requests of 16 and stops at the first that pushed fewer than it asked.
- **Interrupts.** A tick that services a request pushes up to 4 events with interrupts off, and
  may keep them off for up to about 13,042 clocks (measured with 4 pushes that each wake a
  reader, [perf log](../../docs/research/perf-log.md)). This happens only while an MCP host is
  sending, when the host runs the machine in steps and no real-time guarantee holds. It is the
  one exception to the 8,295-clock limit on spans with interrupts off; a tick with no request
  waiting adds one compare and stays inside the limit.

## Exports

`BlitWait` follows `ConPointer`, the last of the [v5 exports](kernel-v5.md#exports), so no earlier
shim moves. The sequencer exports of [kernel v7](kernel-v7.md) follow it in the native v6 kernel,
then `KernelRelease` and the pipe exports that [kernel v5](kernel-v5.md#exports) lists as later
exports, up to `PipeOutput`. The GUI calls of this interface come after `PipeOutput`, so none of
those shims moves either: `DiskFree`, `ConResize` and `ConCursor`, then `ConCreatePixels`,
`ConSurface`, `ConDamage`, `ConDamageTake` and `PaletteSet`, in that order. Their prototypes are
in `<kernel.h>`.
