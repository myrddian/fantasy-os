<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel ABI v9

**Status:** Accepted by the owner 2026-12-12 (rulings E1 to E8 and question Q1; Q2 answered).
Written before any code by Task 9 of
[the V2 library plan](../../docs/superpowers/plans/2026-12-11-graphics-v2-library.md), from the
owner decisions of 2026-12-11 and 2026-12-12 and the kernel section of
[the V2 library design](../../docs/superpowers/specs/2026-12-11-v2-library-design.md#the-kernel-stage-8-for-v2).
Tasks 10 to 13 of that plan implement it. [ADR 0038](../../docs/adr/0038-graphics-v2-contract.md)
§10 and §11 record the decisions.

Kernel ABI v9 specifies the kernel on a Graphics V2 machine
([peripherals v14](../devices/mmio-v14.md)): how it owns, lends, holds and resumes the screen
while saving no graphics memory. It extends [kernel v8](kernel-v8.md) with four exports and
replaces [its interim section](kernel-v8.md#graphics-v2-machines-interim). No shim moves, and
the info block and the task record do not change.

**A V1 machine is unchanged.** Every section below states the
[kernel v6](kernel-v6.md) rule it replaces, and the replacement applies only on a V2 machine.
The new exports exist on both machines; the [epoch](#the-epoch) counts on both, and the
other three behave on a V1 machine as their rows say.

## Detection

Replaces nothing (Stage 8 ruling K1). The kernel reads SYSTEM_FEATURES (`F005E018`) bit 3 once
at boot, behind the sequencer probe and before the scheduler starts, and binds its device layer
to it for the life of the machine, as the selection is fixed
([peripherals v14](../devices/mmio-v14.md#device-selection)). One kernel image serves both
devices. The kernel links neither LIBGFX nor `LIBG2`. On a V2 machine no kernel path reads or
writes a retired address; the device layer is the only kernel code that names a graphics
register other than the display registers of kernel v1.

## Interrupts

Replaces [the Blitter interrupt](kernel-v6.md#the-blitter-interrupt) on a V2 machine, and Stage 8
ruling K3.

- **ENABLE** is `4E7` after boot on a V2 machine: input, Timer 0, Timer 1, sound, frame, Blitter
  and source 10, FRAME_PUBLISHED. It stays `E7` on a V1 machine. On either machine bit 8, the
  sequencer, is also set where the boot probe finds one, as kernel v6 already did, so a machine
  with a sequencer reads `5E7` and `1E7`. Source 7 is enabled on both and
  never rises on V2. Source 9, FRAME_START, is not enabled on either, and its PENDING bit may
  stay set.
- **Source 10's handler** runs directly after the frame source's (source 6) and before the
  Blitter's and sound's. It writes ACK bit 10 first, then makes every
  [`GraphicsWait`](#graphicswait) sleeper ready, in the order they slept, before the handler
  chooses the next task. A publication with no sleeper is acknowledged the same way, so the bit
  never stays set. One handler run serves any number of publications since the last; a sleeper
  compares FRAME_PUBLISHED, not a count of interrupts.
- The order of [interrupt and wait ordering](kernel-v4.md#interrupt-and-wait-ordering) is
  otherwise unchanged, and so are the [interrupt windows](kernel-v6.md#interrupt-windows): the
  wake walks a list bounded by the task table, as the frame source's does.

## Exports

The four exports follow `PipeOutputAttached`, the last [kernel v8](kernel-v8.md#exports)
export, in this order, so no earlier shim moves. In the profile build, the only one `cons32cc`
makes, `PipeOutputAttached` is entry 99 of `kernel_exports` counted from 0, and these are
entries 100 to 103. Their prototypes are in `<kernel.h>`.

| # | Export | Contract | With interrupts off |
| ---: | --- | --- | --- |
| 100 | `U32 GraphicsEpoch(void)` | The [epoch](#the-epoch): changes of the graphics owner since boot, modulo 2^32. One word read without the lock. Both machines | Allowed |
| 101 | `I32 GraphicsOwned(void)` | 1 when the calling task is the graphics owner now, else 0. One compare without the lock. A thread of the owner's program reads 0. Both machines | Allowed |
| 102 | `U32 GraphicsWait(U32 published)` | See [GraphicsWait](#graphicswait). On a V1 machine it is `WaitFrame` and returns 0 | Returns at once, never sleeps |
| 103 | `I32 GraphicsRestores(I32 on)` | The owner declares, with 1, that it handles `LOST` itself, so a [hold](#the-hold) may keep it; 0 withdraws that. Returns 0, -1 from a task that is not the owner, -4 for an `on` other than 0 or 1. The flag is the calling task's, survives a hold and a resume, and is cleared at the task's end. On a V1 machine it is kept and has no effect | Allowed: one compare and one store |

`GraphicsEpoch` and `GraphicsOwned` change together in one span under the lock
([the epoch](#the-epoch)), so a caller that reads both with interrupts off sees both from
before or both from after a change. That is what `LIBG2`'s guarded spans rely on
([LIBG2 v1](libg2-v1.md)). The earlier exports keep their contracts except
`BlitWait` on a V2 machine, below.

## BlitWait

Replaces [BlitWait](kernel-v6.md#blitwait) and the kernel v8 interim's "returns 0 at once" on a
V2 machine (Stage 8 ruling K2). A V1 machine is unchanged.

The device is *quiet* when the GFX_STATUS frame state is IDLE, the commit state is NONE or
REFUSED, and the UPLOAD_STATUS state is IDLE.

- **Quiet.** `BlitWait` returns 0 at once, without a switch.
- **Not quiet.** The caller sleeps a vertical blank at a time, on the frame source as
  `WaitFrame` does, and looks again. It returns 0 at the first look that finds the device quiet,
  and -6 when the device is still not quiet at the 64th vertical blank after the call
  (`GFX_SETTLE_FRAMES`, ruling K5's bound).
- **Where it cannot wait** (interrupts off, or the idle task) it looks once: 0 if quiet, else -6.
- **Who may call.** Any task, as before. It tells nothing about whose work it waited for. A task
  that calls it while another program commits a frame every vertical blank never finds the
  device quiet and gets -6 after 64 blanks, about 1.07 s. An epoch change does not end the wait.
- **Ending a waiter.** A killed or trapped sleeper leaves the list before its slot is released,
  as for `WaitFrame`.

**The bound.** `FRAME_COST_MAX` is 16,000,000 edges, exactly 60 vertical-blank intervals, and a
frame whose completion edge is a vertical-blank edge is published on it
([vertical-blank steps](../devices/mmio-v14.md#vertical-blank-steps)). So a frame in flight at
the call is published by the 60th blank after the call, and a commit VALIDATING at the call
leaves its 5,120-edge copy window within the first interval. 64 blanks therefore cover one frame
of any cost with four to spare. They do not cover a frame that follows it: a device that keeps
receiving commits is not quiet, which is what -6 reports.

## GraphicsWait

New. The library's wait for a publication (design ruling V7).

| Case | Result |
| --- | --- |
| FRAME_PUBLISHED differs from `published` | Returns FRAME_PUBLISHED at once. The compare is under the lock |
| Equal | Sleeps until source 10's handler or the next [epoch](#the-epoch) change makes it ready, then returns FRAME_PUBLISHED as read then |
| From the idle task, or with interrupts off | Returns FRAME_PUBLISHED at once, never sleeps |
| A V1 machine | `WaitFrame`: returns 0 at the next vertical blank, or at once where `WaitFrame` would. An epoch change does not end it |

- **The caller's order.** A caller reads `p` = FRAME_PUBLISHED *first*, then tests whether a
  frame is in flight (frame state RUNNING or COMPLETE), and only then calls `GraphicsWait(p)`.
  Read the other way round, a publication between the test and the read would hand
  `GraphicsWait` the new value, and it would sleep until a later publication that may never
  come. In this order the publication either shows in the frame state (IDLE, so the caller does
  not sleep) or makes `GraphicsWait` see a value that differs from `p`.
- **No lost wake.** The compare and the sleep are one span under the lock, so a publication
  cannot fall between them.
- **Who may call.** Any task. A return may follow an epoch change with FRAME_PUBLISHED unchanged,
  so the caller tests ownership and the epoch after every return.
- **The held state.** A held sleeper that is woken is only made ready to resume, as every wake of
  [the held state](kernel-v6.md#the-held-state).
- **Ending a waiter.** A killed or trapped sleeper leaves the list before its slot is released,
  and a later publication readies nobody for it.

## The epoch

New, on both machines (Stage 8 ruling K11, without its LIBGFX clause, which is the V1 stream's).
The epoch starts at 0 at boot and rises by exactly one at each of six events:

| Event | The new owner |
| --- | --- |
| A first claim: `GraphicsAcquire` while nobody owns | The caller |
| A borrow ([borrowing](#borrowing), step 3) | The borrower |
| A hold ([the hold](#the-hold), step 9) | The lender |
| A resume ([GraphicsResume](#graphicsresume), step 7) | The borrower |
| A borrower's end with its lender alive ([a borrower's return](#a-borrowers-return)) | The lender |
| An owner's end with no lender ([graphics task end](#graphics-task-end)) | Nobody |

It does not rise at `SceneLease`, `SceneReturn` or a lease's end, a console switch,
`GraphicsLend`, or a `GraphicsAcquire` by the task that already owns.

- **One span.** The owner field and the epoch change in one span under the lock with interrupts
  off. On a V2 machine every change of owner also follows a GRAPHICS_RELEASE in the same span or
  an earlier one, so a frame the old owner commits after the change is never started.
- **The wake.** Each rise makes every `GraphicsWait` sleeper ready, so a lender asleep in the
  library returns and finds the screen gone.
- **`GraphicsOwned`** reads 1 for the task named in the table from the moment of its event.
  While the screen is between owners (a hold before step 9, a resume before step 7, a return
  before its last step) it reads 0 for every task but the owner of record, and the owner of
  record is held, in the kernel call, or ended. A lender stays the owner until step 3 of a
  borrow, and what it commits before then is discarded by that step's release.

## Graphics task end

Replaces the Blitter clauses of [graphics task end](kernel-v6.md#graphics-task-end) on a V2
machine (Stage 8 ruling K4, accepted).

When the owner exits, is killed or traps, a lease it granted returns first, as in kernel v6, and
then the release writes GRAPHICS_RELEASE, 0 to GLYPH_CONTROL and the reset region table (region 0
the 1024 × 768 identity, regions 1 to 15 zero). It writes no Blitter or queue register.
GRAPHICS_RELEASE sets STOP, clears ONCE, discards a commit that has not started and aborts an
open upload; a frame in flight completes and is published.

- **With no lender** the release restores the console's seven display registers (MODE, RASTER,
  PRESENT_CONTROL, PRESENT_ORIGIN, PRESENT_CLIP_ORIGIN, PRESENT_CLIP_SIZE, PRESENT_KEY), nobody
  owns, and the epoch rises. The release does not wait for the frame in flight. The text console
  is shown at once; the next owner's open waits for IDLE itself. The working set is left as it
  is.
- **With a lender** the end is [a borrower's return](#a-borrowers-return).
- The task's `GraphicsWait` and `BlitWait` waits end and its `GraphicsRestores` flag is cleared,
  as every per-task wait and flag.

## Borrowing

Replaces steps 3 to 5 of the borrow in [lending the screen](kernel-v6.md#lending-the-screen) on
a V2 machine. Steps 1, 2 and 6 and every other rule of that section stand.

1. As kernel v6: the borrow is reserved, a lease returns, the lender's graphics sequencer jobs
   end and drain.
2. As kernel v6: the lender's seven display registers are kept.
3. **The release.** GRAPHICS_RELEASE, and in the same span the borrower becomes the owner and
   the epoch rises. No Blitter or queue register is written.
4. **The settle and the zero set.** The kernel waits for a quiet device ([K5](#rulings)) and
   zeroes both working banks, the 16,384-byte descriptor bank at `F0260000` and the 4,096-byte
   list bank at `F0264000`, in steps under the lock.
5. **The borrower's start.** The reset region table and the glyph plane off. No `BLIT_MODE`
   and no BLIT_QUEUE_CONTROL.
6. As kernel v6: the borrower's console is shown and `0900xx01` is queued for the lender.

No bind frame is published at a borrow: the borrower's library publishes its own at its open,
and until then the last published picture stays, with the glyph plane off and the regions reset.

## The bind frame

New (design ruling V9, accepted by the owner 2026-12-12). Display bindings change only at a
publication, so whenever the screen passes to a task that was not showing it (a hold, a
borrower's return, a resume), the kernel publishes one frame for that task's RASTER before the
task owns the device. The kernel is then the only writer ([arbitration](#arbitration-of-the-working-set)).

**The working set**, written over the zeroed banks:

| Slot or word | Contents |
| --- | --- |
| Slot 0, words 0 and 1 | The raster pair of the mode: `000000` and `0C0000` for a 1024 × 768 RASTER, `220000` and `2E0000` for 640 × 480 |
| Slot 0, words 2 and 3 | The scene pair, `180000` and `1CB000` |
| Slot 0, word 4 | SCENE_SIZE 640 × 480, `01E00280` |
| Slot 0, word 5 | `33`: both pairs valid, both flipped |
| Slot 1 | The raster back surface: base 0, W × H, stride W, 8 bpp, VRAM, role 1, VALID |
| Slot 2 | The scene back surface: base 0, 640 × 480, stride 640, 8 bpp, VRAM, role 2, VALID |
| Slots 32 and 33 | `FILL` transfer descriptors: destination slot 1 and slot 2, at 0,0, the surface's size, colour 0, mode 0 |
| List words | `FILL` 32, `FILL` 33, `END` |

W × H is 1,024 × 768 or 640 × 480 by the RASTER mode.

**The commit.** GFX_CONTROL = STOP | ONCE, COMMIT, then the kernel yields until the commit state
leaves VALIDATING. REFUSED is a failed bind frame. PENDING: the kernel reads
`p` = FRAME_PUBLISHED, clears STOP (GFX_CONTROL = ONCE), and waits until FRAME_PUBLISHED differs
from `p`, a vertical blank at a time. The start sets STOP again, so the frame runs once. Then the
kernel zeroes the working set again, so the new owner finds it zero. A commit that a
GRAPHICS_RELEASE discards before its start, or a frame not published within eight blanks, is a
failed bind frame, so the kernel never waits without bound.

**GFX_CONTROL after a handover** reads `3`, STOP | ONCE: the bind frame's start sets STOP and
keeps ONCE. Every handover that publishes a bind frame (a hold, a borrower's return, a resume)
and a failed resume leave it so. The LIBGFX compatibility driver relies on ONCE being set: a
session whose ONCE, RASTER and MODE are its own and whose frame-descriptor word 5 is zero has had
its screen handed back, and rebinds its working set ([the callers](#the-callers)).

**The cost**, by [the command-list ISA](../graphics/command-list-v1.md#frame-cost): a `FILL` of
W × H at even offsets has `T` = H × W / 2 transfers and costs `c = 1 + 32 + 8 × H + 2 × T`, and
adds its W × H destination bytes to the memory term. `END` costs 1.

| RASTER mode | Raster `FILL` | Scene `FILL` | Bytes | C = 64 + Σc + 4,096 + bytes / 8 | Published |
| --- | ---: | ---: | ---: | ---: | --- |
| 1024 × 768 | 792,609 | 311,073 | 1,093,632 | 1,244,547 | At the 5th vertical blank after its start |
| 640 × 480 | 311,073 | 311,073 | 614,400 | 703,107 | At the 3rd vertical blank after its start |

COMMIT_COST reads C. From a quiet device a bind frame starts at the first vertical blank after
its 5,120-edge copy window, so it is published within C + 2 intervals of the COMMIT.

**What it shows.** Both back pages are filled with palette entry 0 and both pairs flip, so the
display shows entry 0 of the raster palette and, where the presentation registers place the
scene, entry 0 of the scene palette. GRAPHICS_RELEASE has turned the Display Copper off, so no
Copper move rewrites entry 0.

## The hold

Replaces [the hold key](kernel-v6.md#the-hold-key)'s steps 4 to 7, [the save list](kernel-v6.md#the-save-list)
and the kernel v8 interim's hold on a V2 machine (Stage 8 rulings K6, K7, K8 replaced). The key,
HOLD, its life, the held state and the limits of kernel v6 stand. For each hold, HOLD:

1. holds the borrower's tasks, ends their graphics and sound sequencer jobs and silences sound,
   as kernel v6 steps 1 to 3, and waits for those jobs to drain;
2. **if the borrower's `GraphicsRestores` flag is clear**, ends the borrower with exit code -1.
   Its end is [a borrower's return](#a-borrowers-return), and the lender gets `0901xx03`
   (returned, bit 16 set), as the kernel v8 interim does. The hold stops here (owner decision
   D3, accepted 2026-12-12);
3. keeps the borrower's seven display registers (ruling V8). Nothing else is kept;
4. writes GRAPHICS_RELEASE and waits for a quiet device;
5. zeroes the working set;
6. writes the lender's seven registers and gives the borrower's start: the reset region table
   and the glyph plane off, so the borrower's regions and glyphs do not show over the lender;
7. publishes [the bind frame](#the-bind-frame) for the lender's RASTER;
8. zeroes the working set;
9. makes the lender the owner, raises the epoch, shows the lender's console and queues
   `0900xx02`, held.

It takes no pool run and copies no memory, so a hold cannot fail for space: the no-space path of
kernel v6 is not reached on a V2 machine. Up to four borrowers are held, as on V1, at any VRAM
size. The lender then sees one flat colour, entry 0 of whatever raster palette the borrower left,
until it sets its palette and draws. It never sees the borrower's pixels or rows sheared by a
change of raster mode. A lender's bind frame writes no palette entry, since entries 0 to 15 may
be a console's and kernel v6 already has a lender set its theme again.

- **A failed bind frame** (REFUSED) at step 7 ends the borrower with exit code -1, and the lender
  gets the screen by step 9 with `0901xx02`: held, bit 16 set, the borrower gone. This cannot
  happen with a correct kernel, since the bind frame is fixed and valid.
- **A borrower killed during the hold** after step 3 is ended as a held task. Its end does not
  return the screen: nobody owns, `GraphicsAcquire` returns -6, HOLD finishes the steps, makes the
  lender the owner with the epoch raised once, and the lender gets `0900xx02`. A borrower that is
  killed before HOLD reads its `GraphicsRestores` flag at step 2 is held as if the flag were set,
  since its end clears the flag. Once step 2 has found the flag clear, the borrower's end is a
  borrower's return, with `0901xx03`, whenever it comes.
- **A lender that ends during the hold** leaves HOLD to end the borrower once step 8 is done, as in
  kernel v6. The screen then goes to nobody, as at an owner's end with no lender.

## A borrower's return

Replaces [the borrower's end](kernel-v6.md#lending-the-screen) on a V2 machine. When a borrower
exits, is killed or traps while its lender is alive, its task end writes the release of
[graphics task end](#graphics-task-end) and nobody owns: `GraphicsAcquire` returns -6, as while a
borrow is under way, and the hold key does nothing. The dying borrower cannot wait for a frame,
so HOLD, which exists while a screen is lent or borrowed, takes the rest:

1. waits for a quiet device;
2. zeroes the working set;
3. writes the lender's seven registers and gives the borrower's start;
4. publishes the bind frame for the lender's RASTER;
5. zeroes the working set;
6. makes the lender the owner, raises the epoch, shows its console and queues `0900xx03`, or
   `0901xx03` for an end that the hold key caused.

So the 1024 × 768 pair is bound before `0900xx03` reaches a 1024 lender of a 640 borrower. A
lender that ends during these steps leaves the screen to nobody at step 6, with the epoch raised
once, as an owner's end.

## GraphicsResume

Replaces the restore of [GraphicsResume](kernel-v6.md#graphicsresume) on a V2 machine (Stage 8
ruling K14 replaced; the region and glyph rule accepted by the owner 2026-12-12). Its -4 and -6
guards stand. In the caller's time:

1. it ends the caller's graphics sequencer jobs and returns a lease, as kernel v6, writes
   GRAPHICS_RELEASE and waits for a quiet device;
2. keeps the caller's seven display registers for the borrower's later return;
3. zeroes the working set, writes the borrower's seven kept registers, and gives the borrower's
   start: the reset region table and the glyph plane off, since the lender's text, such as the
   GUI's glyph-plane panes, would otherwise show over the black;
4. writes black, `000000`, to entry 0 of the raster palette (`F0050000`) and of the scene palette
   (`F0252000`);
5. publishes [the bind frame](#the-bind-frame) for the borrower's RASTER;
6. zeroes the working set;
7. makes the borrower the owner, raises the epoch, shows it, gives the sound claim back as
   kernel v6 does, queues `0900xx01` for the caller and lets the hold's tasks go, four entries at
   a step.

With entry 0 black in both palettes, both back pages filled with 0 and both pairs flipped, a
resumed program shows black whatever its kept presentation registers enable. The two palette
words are a write, not a save: the borrower's palettes are lost either way.

| Result | When |
| --- | --- |
| 0 | Done |
| -4 | Kernel v6's cases, or the borrower was killed during steps 1 to 6 |
| -5 | Only when the device refuses the bind frame |
| -6 | Kernel v6's cases |

**A failure after step 1** (-4 for a kill, -5 for a refusal) restores the caller's seven
registers, zeroes the working set, writes GFX_CONTROL `3` (STOP | ONCE, as after every handover),
raises the epoch once and leaves the caller the owner, so the caller's library reports `LOST` and
the caller redraws; a LIBGFX caller rebinds. After -5 the borrower stays held and may
be resumed again or killed.

## Work in flight

Stage 8 ruling K15, accepted, replacing kernel v6's queue rule on a V2 machine. A frame that is
running at a release completes and is published; the settle waits for it. A commit that has not
started is discarded by the release and nothing re-arms it. An open upload is aborted. None of
them is restored. A `LIBG2` program sees its fences for them end in `CONFLICT` or `LOST`
([LIBG2 v1](libg2-v1.md)).

## Arbitration of the working set

Stage 8 ruling K13, accepted. The kernel writes the working banks, GFX_CONTROL and COMMIT only
while it is the only writer: after a GRAPHICS_RELEASE and a settle, with the old owner no longer
the owner (or held, or ended) and the new owner not yet the owner. The bind frame is the only
list the kernel builds; there are no copy frames. A `LIBG2` lender that runs on writes nothing,
because each of its device writes is in a span with interrupts off that tests `GraphicsOwned`
and the epoch first (design ruling V16). Any other lender follows kernel v6: it stops touching
the graphics hardware until it gets the screen back.

## The scene lease

Stage 8 ruling K16, accepted. `SceneLease`, `SceneReturn` and `SceneLessee` keep their contracts
and their table of [when the lease returns](kernel-v6.md#the-scene-lease). On a V2 machine "a
return writes no register" also means the kernel writes no bank. A lease ends at a borrow, a
hold and a resume, and the epoch tells both sessions. `LIBG2` takes no lease, and its submits
return BUSY while `SceneLessee()` is not 0 (design ruling V14).

## The sequencer

Stage 8 ruling K17, accepted. On a V2 machine `SeqOpen` returns -4 for a configuration that
claims graphics scratch, and the device refuses the retired endpoints itself. The lending rules
of [the sequencer while lent](kernel-v6.md#the-sequencer-while-lent) are unchanged; on V2 a
graphics job can reach only the display endpoints that peripherals v14 keeps, all of them
registers or memories the bind frame or the borrower's start resets, or that a resumed program
sets again.

## Console switching

Unchanged from [console switching](kernel-v6.md#console-switching) on both machines. A text
console over a V2 owner keeps MODE, RASTER and palette entries 0 to 15, as on V1, and the owner
keeps running and committing unseen: FRAME_STARTED rises. The epoch does not change, so
`LIBG2` does not report `LOST`, and Ctrl+Alt+F12 shows its picture again. The device refuses no
RASTER write on V2, so the "refused RASTER" rule of kernel v6 can only arise from a sequencer
job, which the first key ends.

## What is not saved

Stage 8 ruling K9, extended to everything. On a V2 machine a hold keeps the borrower's seven
display registers and nothing else. Not saved: every byte of VRAM (both raster pairs, the scene
pages, the tile and map stores, both staging areas, the bitmap heap and the asset heap), TRAM,
the working banks (zeroed), both palettes (entry 0 of each written black at a resume), the glyph
map, glyph RAM and the glyph registers (GLYPH_CONTROL is 0 after every handover), the Display
Copper banks and its select, and the region table (reset). Sound is silenced as in kernel v6.
Text RAM and Font RAM stay the kernel's copy of the shown console.

The VRAM the frame builder reserved for a kernel save, `600000–7FFFFF`, is unused; its use is
decided at the cut-over ([LIBGFX v3 frames](libgfx-v3-frames.md#vram-map)). There is no
`GraphicsPartition`: the bitmap heap and the asset heap belong whole to whoever owns the screen.

## The callers

The owner's scope cut of 2026-12-12 keeps the GUI on LIBGFX, which runs on a V2 machine through
the Stage 7 compatibility driver, and moves one demo to `LIBG2`. So on a V2 machine:

- a `LIBG2` program calls `GraphicsRestores(1)` at its open, is held by the hold key, and
  reports `LOST` after the epoch changes;
- a LIBGFX program does not call it, so as a borrower it is ended by the hold key with
  `0901xx03`, until the V1 stream gives LIBGFX a restore;
- a LIBGFX lender, such as the GUI, redraws after `0900xx02` and `0900xx03` as kernel v6 already
  requires, and finds its working set zero (Stage 8 ruling K12). The Stage 7 compatibility driver
  rebinds itself after an epoch change (owner's answer (a) to question Q2, 2026-12-12): when it
  finds frame-descriptor word 5 zero (K12) it runs `gfx2_set_init` again, rewrites its programs and
  drops the open batch, so the GUI keeps working after a hold or a return without reopening. That
  was built in Task 13 of the V2 library plan.

The interim ownership rule of LIBG2 v1 before these exports (plan ruling N6: a session had lost
the screen when ONCE was clear or RASTER or MODE was not its own) ended when the library came to
use them ([LIBG2 v1](libg2-v1.md#kernel-abi-v9), plan Task 14). Its lasting cost, that one
GRAPHICS_RELEASE by another party leaves a session in CONFLICT for the rest of its life and its
`g2_close` writing nothing (Task 2 review, minor 2), went with it.

## Rulings

Stage 8 rulings are those of [the Stage 8 plan](../../docs/superpowers/plans/2026-12-10-graphics-v2-stage8-kernel.md#rulings).
"Accepted" means accepted by the owner on the date given.

| Ruling | Status in kernel v9 |
| --- | --- |
| K1 | Accepted 2026-12-11. [Detection](#detection) |
| K2 | Replaced by kernel v9, owner 2026-12-11: `BlitWait` waits for a quiet device ([BlitWait](#blitwait)) |
| K3 | Replaced by kernel v9, owner 2026-12-11: source 10 is enabled, ENABLE `4E7` on V2 ([interrupts](#interrupts)) |
| K4 | Accepted 2026-12-11. [Graphics task end](#graphics-task-end) |
| K5 | Accepted 2026-12-11. The settle waits a vertical blank at a time for a quiet device. Its primitive (`gfx_device_settle`) is bounded: at 64 blanks it logs one line, `graphics: the device has not settled in 64 frames; still waiting`, and returns. A caller that must wait on then polls quietly a vertical blank at a time, so a settle logs once in total (controller ruling, Task 10 review, 2026-12-12). After a GRAPHICS_RELEASE the device is quiet within 60 blanks, so the line marks a fault. `BlitWait` uses the same bound and returns -6 |
| K6 | Replaced by kernel v9, owner 2026-12-11: no RAM save ([the hold](#the-hold)) |
| K7 | Replaced by kernel v9, owner 2026-12-11: no VRAM save and no reserve |
| K8 | Replaced by kernel v9, owner 2026-12-11: four holds at any VRAM size |
| K9 | Accepted 2026-12-11, extended to everything by the no-save decision ([what is not saved](#what-is-not-saved)) |
| K10 | Replaced by kernel v9, owner 2026-12-11: no `GraphicsPartition` |
| K11 | Accepted 2026-12-11. [The epoch](#the-epoch). Its LIBGFX clause (`gfx2_residency_reset`) is the V1 stream's |
| K12 | Accepted 2026-12-11: the working set is zero after a borrow, a hold and a return. Its sentence "a resumed borrower finds its own banks restored" described the replaced K6 and is void; on V2 a resumed borrower finds them zero (question Q1, accepted 2026-12-12) |
| K13 | Accepted 2026-12-11. [Arbitration](#arbitration-of-the-working-set). Its sentence "a kernel list has a frame descriptor with no valid pair" described K7's copy frames; the bind frame names valid pairs by ruling V9; the sentence is void (question Q1, accepted 2026-12-12) |
| K14 | Replaced by kernel v9, owner 2026-12-11: [GraphicsResume](#graphicsresume) publishes the bind frame of ruling V9 |
| K15 | Accepted 2026-12-11. [Work in flight](#work-in-flight) |
| K16 | Accepted 2026-12-11. [The scene lease](#the-scene-lease) |
| K17 | Accepted 2026-12-11. [The sequencer](#the-sequencer) |
| K18, K19 | Accepted 2026-12-11. LIBGFX and header rulings, not kernel ABI; this plan does not build them |
| K20 | Accepted 2026-12-11. Kernel consoles are not graphics callers |
| K21 | Accepted 2026-12-11. The V2 runs of kernel suites are `-v2` targets that pass `GRAPHICS_ARGS` |
| V7, V8, V9 | Design rulings, accepted with the design's kernel section: owner decisions of 2026-12-11, and the resume's region reset and glyph plane off on 2026-12-12 |
| D3 | Accepted 2026-12-12. `GraphicsRestores`; a borrower without it is ended by the hold key |

**Rulings of this draft**, all accepted by the owner 2026-12-12:

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| E1 | The four exports are entries 100 to 103, after `PipeOutputAttached`. Accepted by the owner 2026-12-12 | None: appending moves no shim |
| E2 | `GraphicsRestores` returns -4 for an `on` other than 0 or 1, as `GraphicsLend` does. Accepted by the owner 2026-12-12 | One compare |
| E3 | `GraphicsWait` with interrupts off returns FRAME_PUBLISHED at once, as from the idle task. Accepted by the owner 2026-12-12 | A caller that waits with interrupts off would spin; `LIBG2` returns BUSY first and never does |
| E4 | At a borrow, GRAPHICS_RELEASE and the change of owner and epoch are one span, before the settle, so a lender's commit after the release is never started. Accepted by the owner 2026-12-12 | None found |
| E5 | During a borrower's return nobody owns, and `GraphicsAcquire` returns -6 until HOLD makes the lender the owner. Accepted by the owner 2026-12-12 | A program that polls `GraphicsAcquire` retries a few frames longer |
| E6 | A `GraphicsResume` that fails after its release (-4 or -5) raises the epoch once and leaves the caller the owner with its registers back and the working set zero. Accepted by the owner 2026-12-12 | Without the rise the caller's library would not learn that its working set was zeroed |
| E7 | A refused bind frame at a hold ends the borrower and gives the lender `0901xx02`. Accepted by the owner 2026-12-12 | Unreachable with a correct kernel |
| E8 | Source 10's handler runs directly after the frame source's. Accepted by the owner 2026-12-12 | None: source 7 never rises on V2 |

## Questions answered

- **Q1** (accepted by the owner 2026-12-12: both sentences are void). K12 and K13 were accepted as written on 2026-12-11, and each has one sentence that only
  made sense with the replaced save (K12's restored banks, K13's list with no valid pair). This
  draft treats those sentences as void under the owner's no-save decision of the same day. Does
  the owner agree?
- **Q2** (answered (a) by the owner 2026-12-12: the compatibility driver rebinds itself, as
  [the callers](#the-callers) state). The GUI stays on LIBGFX (scope cut, 2026-12-12). After a
  hold or a return it finds its working set zero, frame-descriptor word 5 zero, and GFX_CONTROL
  `3`, ONCE set by the bind frame. The Stage 7 compatibility driver rebinds itself then (Task 13
  of the plan), so the GUI does not reopen.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
