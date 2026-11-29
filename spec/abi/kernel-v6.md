# CONS-32 kernel ABI v6

Kernel ABI v6 adds the kernel side of the glyph plane and Blitter signalling of
[ADR 0030](../../docs/adr/0030-glyph-plane.md) and [peripherals v10](../devices/mmio-v10.md) to
the [native v6 kernel](packed-native-v6.md), `build/kernel.c32n`. It otherwise keeps the
[kernel v5 ABI](kernel-v5.md): its export shims, the info-block version, the task-table format
and the virtual consoles are unchanged.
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

## Exports

`BlitWait` follows `ConPointer`, the last of the [v5 exports](kernel-v5.md#exports), so no earlier
shim moves. Its prototype is in `<kernel.h>`.
