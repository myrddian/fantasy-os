<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0038 · Graphics V2 contract: two memory pools, an upload window and free-running command lists

**Status:** Proposed. The owner decided the direction on 2026-12-10, after an architecture exploration and an independent review. Items marked *ruling* were decided by the writer and are open to the owner's correction.

## Context

Graphics V1 ([ADR 0013](0013-graphics-device.md), [0017](0017-copper-blitter.md), [0030](0030-glyph-plane.md), [0031](0031-blitter-v2.md)) guarantees pixel throughput:

- fixed budgets that always fit in a frame;
- a fixed render duration `D`;
- composition while the screen is drawn;
- graphics memory mapped into the CPU's address space with fixed wait edges.

On the MiSTer reference board, the C17 model is the authority, but several of these contracts cannot be honoured:

- **The CPU's memory window.** A RAM access is "issue and latch, one wait, ready" ([processor v1](../../spec/microarchitecture/processor-v1.md)), so data is due 125 ns after issue. A device access, including the legacy 640 × 480 framebuffer, allows 62.5 ns.
- **The board's two memories.**
  - **The SDRAM add-on** is wired to FPGA pins and can give fixed latency under a suitable controller. MiSTer's own SNES and Genesis cores keep exact console timing on it this way: a clock that is an integer multiple of the system clock, closed-page accesses, fixed slots, and refresh at times the machine decides.
  - **The DDR3** belongs to the ARM side and is shared with Linux and the video scaler. A community measurement puts its mean latency at 25–31 port clocks, roughly 190–310 ns. No tail figure is published.
- **What follows.** CPU-mapped graphics memory in DDR3 cannot meet even the mean. A render with a fixed `D` against DDR3 cannot be guaranteed.
- **MiSTer practice.** The PSX and Minimig cores keep exact-timing memory on SDRAM and put latency-tolerant memory on DDR3, hiding latency with bursts, FIFOs and line RAM.

No third-party software exists yet. Every program that touches graphics is in this repository, and most use libgfx. So this is the cheapest time to change the guest contract.

[ADR 0035 (asynchronous disk)](0035-asynchronous-disk.md) already moved one device to a completion-based contract. [ADR 0025](0025-emulator-realtime.md) already treats the guest clock as decoupled from wall time.

## Decision

### 1. The trade (owner)

V2 gives up V1's throughput guarantee in exchange for flexibility and software management, and stays deterministic:

- There are no fixed budgets. Software decides how much work a frame holds.
- The frame rate is the work's cost, rounded up to whole frames.
- The same work always finishes on the same VBlank.
- Nothing promises that a frame fits in one VBlank interval.

### 2. Two memory pools (owner)

**The CPU pool is the SDRAM add-on.** It holds main RAM and the sound device's private sample RAM. Its controller is deterministic:

- **Clock.** An integer multiple of the 16 MHz guest clock, from the same PLL. 96 MHz with CAS latency 2, or 128 MHz with CAS latency 3, is chosen by board measurement (*ruling*).
- **Closed page.** Every access auto-precharges, so every access costs the same.
- **Fixed slots.** The CPU transaction latch, which the sequencer channels share, has priority. Sample-RAM reads use their own bank pair.
- **Only guest-synchronous requesters.** No pixel-clock or graphics-engine traffic.
- **Refresh** is issued only on bus-free edges, which the C17 model already tracks (ADR 0032). If none occurs before a deadline, one stall edge is inserted (*ruling*). The rule is architectural and modelled exactly. RAM access timing stays "issue and latch, one wait, ready".

**The VRAM pool is the DDR3.** It holds every framebuffer, raster page, scene buffer, surface, tileset, map and Blitter scratch. Only the graphics engines and scanout reach it, through bursts.

### 3. No CPU-mapped VRAM (owner)

No CPU address reaches VRAM.

**Removed from the CPU map:**

| Range | Contents |
| --- | --- |
| `F0000000–F004AFFF` | The legacy 640 × 480 framebuffer |
| `F0100000–F01BFFFF` | The 1024 × 768 framebuffer and its private pages |
| `F0200000–F024FFFF` | Tile RAM and both maps |
| `F0260000–F029FFFF` | Graphics scratch |

**Kept CPU-mapped, because they are block RAM with fixed timing:**

- video and Copper registers;
- the Copper banks;
- palettes;
- text and font RAM;
- the glyph map and glyph RAM;
- the new command-list and descriptor banks;
- the new upload window.

The sprite table at `F0250000` becomes part of the descriptor bank. The exact map is assigned in a new bus memory version.

**What replaces CPU access to VRAM:**

- **Logic-mode drawing** moves to the Blitter's logic modes.
- **`gfx_raster_copy`** becomes an upload.
- **Reading pixels back** becomes an asynchronous download, specified later. It is not needed for the first version.

### 4. The upload window keeps the single bus master (owner)

ADRs 0017, 0030 and 0031 stand: the CPU is the only master on the CPU pool. Data reaches VRAM only by being pushed into the upload window, a block-RAM FIFO in the graphics device, which drains it into DDR3 through its own port. The rules (*ruling*):

1. **Open.** The CPU opens an upload with a destination VRAM region and a length.
2. **Refusal.** A destination referenced by the active or pending command lists is refused with a status, never waited on. Software streams assets into a spare region and switches descriptors at the next commit.
3. **Drain rate.** The FIFO drains at a fixed architectural rate, so FIFO-full waits are deterministic. The physical buffer is deeper, to absorb DDR3 stalls. An overflow is covered by rule 8.6.
4. **Visibility.** Uploaded data is visible to frames that start after its architectural drain-completion edge and a `COMMIT` that references it.

Block stores reach about 6.25 MB/s ([ADR 0029](0029-fast-block-operations.md)). Uploads are therefore for assets and damaged rectangles, not whole frames, and work that can stay in VRAM uses Blitter VRAM-to-VRAM operations.

Making the window a sequencer `COPY` destination is a separate amendment to ADR 0032's destination ruling. It is not part of this decision.

### 5. Graphics engines on VRAM (owner)

- **The Blitter** keeps every V1 operation and covers every pairing:

  | Operation | Direction |
  | --- | --- |
  | `LOAD` | VRAM → TRAM |
  | `STORE` | TRAM → VRAM |
  | `MOVE` | TRAM → TRAM |
  | `COPY`, `KEY`, `FILL`, `EXPAND`, `LINE` | VRAM → VRAM, through a burst buffer |

  V1's overlap rules carry over.
- **TRAM** is explicitly managed local memory in block RAM, modelled on the PS2 Graphics Synthesizer's local memory. It is banked to feed every pixel-processor lane every clock. It has separate input, map and output regions, with output rendered in bands. It has no CPU mapping and no transparent caches. Its contents and residency are architectural state.

  **Size (owner).** TRAM is a machine parameter that the hardware reports, as RAM size is reported under [ADR 0016](0016-memory-layout.md). The architecture guarantees at least:

  | Region | Guaranteed minimum |
  | --- | --- |
  | Input | 64 KiB, in 4 banks |
  | Map RAM | 16 KiB |
  | Output | 2 × 32 KiB band buffers |

  That is about 147 M10K blocks, which fits beside every other block-RAM user even with a heavy MiSTer framework. Read-only registers report each region's size.

  - libgfx reads them and uses whatever is present.
  - Programs written for the minimum run on every machine.
  - The C17 model is configured with the same sizes as the machine it models, so replays and snapshots stay exact for a given configuration. A snapshot records the sizes and is refused by a machine with different ones.
  - An FPGA build may provide more, for example 96 or 128 KiB of input, once the framework's real block-RAM use is measured.
- **Pixel processors** are four SIMD lanes, **programmable from the first version.** A fused sampling slot (tilemap, sprite and affine fetches with V1's exact arithmetic) issues alongside a general ALU slot. Programs are straight-line with predication, so each program's cost is static.
- **The command processor** runs a bounded list ISA: forward jumps, bounded loops and calls, and a per-list command cap. A scoreboard makes overlapped execution equal to execution in list order. It generalises the ADR 0031 Blitter queue.

### 6. Frame model (owner)

1. **Free-running.** The command processor re-runs the persistent list every frame. A frame starts at a VBlank. The first VBlank after it completes publishes it and starts the next frame, so a 2.5-interval frame restarts at VBlank 3. No VBlank is a completion deadline. A VBlank that falls while a frame runs publishes and starts nothing.
2. **Atomic commit** (*ruling*). There are three copies each of the list bank and the descriptor bank: working, pending and active.
   - The CPU edits the working copy.
   - A `COMMIT` write makes it pending.
   - The starting VBlank activates the pending copy if a commit happened; otherwise it re-runs the active one.
   - A background copy refreshes the working copy. CPU writes during it wait a fixed, modelled number of edges.

   A half-edited list is never latched.
3. **Publication** swaps front and back atomically and latches the Display Copper. Partial frames are never visible.
4. **Signals.** A start interrupt tells software its commit was latched. A stop bit ends restarts, for exit, mode changes and screen lending.
5. **Exact timing.** Every guest-visible event is a pure function of guest state, the latched lists and the edge count. This covers frame start, publication, upload waits and refusals, and lock refusals. Each frame's completion edge is `e_vb + C`, where C comes from an architectural cost model. Its memory term has a rate-latency form, `L_frame + bytes / R_min`, with measured and versioned constants.
6. **The guest clock-enable stall is the designed mechanism.** If physical work is not finished at its architectural edge, the guest clock stops until it is. The architecture stays exact under any DDR3 behaviour. Stalls cost wall-clock time, not guest-visible behaviour.
7. **Physical counters are not guest-visible.** Stall count and total, DDR3 latency and scanout underflow are exposed on the host debug path only.
8. **The first version exposes only frame start and publication.** Mid-frame `SIGNAL` interrupts come later.

### 7. Software (owner)

- **libgfx is the graphics interface.** Every direct graphics access in the system moves behind it: the kernel graphics files and about eight user files, including Robo Maze's `button.c` and `title-art.c`, `system/gui/look.HC` and `system/graphics/copper.c`.
- **The transition is one move, with V1 as a fallback device (owner, 2026-12-10).**
  - **Two devices.** Until V2 is ready, the machine carries both graphics devices. **V1** is today's device, under bus memory v8 and peripherals v13. **V2** is the new device, under bus memory v9 and peripherals v14.
  - **One per machine.** A machine configuration selects exactly one. The two address maps overlap, so they are never present together. The C17 model, the emulator, snapshots and the desktop all carry the selection.
  - **Detection.** A new `SYSTEM_FEATURES` bit reports that the V2 device is present ([peripherals v12 system](../../spec/devices/mmio-v12-system.md)). V1 machines read it as zero.
  - **libgfx gains a driver layer.** It reads the bit when a session opens and binds one of two drivers:
    - a **V1 driver** over today's registers;
    - a **V2 driver** over command lists, `COMMIT` and the upload window.

    Programs call only libgfx, so they run unchanged on either device.
  - **The cut-over is a single move.** When the V2 device meets the conditions under Consequences, the V1 device and its driver are removed together. Bus memory v9 and peripherals v14 then become the only graphics contract. There is no interim specification that half-keeps V1.
  - **The V1 device is the reference.** Until the cut-over, it is both the working fallback and the differential oracle for the V2 device. The same libgfx calls must produce byte-identical composed frames on both devices.

### 8. Output path (owner)

**The architecture defines the composed picture, not how it reaches the screen.** The pixels `cons32_video_compose` produces stay the reference:

- the raster;
- the scene window and key;
- per-row Display Copper effects;
- raster regions;
- the glyph plane.

These are the two implementations:

- **The FPGA targets MiSTer's scaler.** At each publication, and whenever display state changes, a composition pass writes the finished picture to a DDR3 framebuffer, and the scaler scans it out.
  - Per-row palette effects need an RGB format there (24 or 32 bits), not the scaler's single-palette 8-bit mode.
  - The framebuffer base is committed in one step, as Minimig's `rtg.v` does.
  - Which HDMI frame first shows a publication may vary. Nothing guest-visible depends on it.
- **The software implementation does not model the scaler.** The C17 model and the emulator keep composing with `cons32_video_compose` and presenting through SDL and the headless export, as today. The composition pass is a hardware detail, checked against that function's output.

### 9. Amendment: the V1-style libgfx calls are frozen (owner, 2026-12-11)

Decided by the owner on 2026-12-11, while the V2 driver of [LIBGFX v3](../../spec/abi/libgfx-v3.md) was being written. It amends §7.

- **Frozen.** The V1-style libgfx calls are the calls of [LIBGFX v1](../../spec/abi/libgfx-v1.md) and [v2](../../spec/abi/libgfx-v2.md): immediate drawing, bitmaps, raster text, the Blitter queue, the scene record and the rest. They stay on both drivers as a compatibility layer, with their names, arguments, status values and results. They are not extended: no call of theirs gains an argument, a flag, a mode or a new behaviour, on either driver.
- **New features are V2-native.** A new graphics feature is a call of the V2-native interface, which is shaped by the V2 device's model: batches, frames, fences, residency and lists. LIBGFX v3 lists those calls, and Stage 7 Tasks 8 to 12 of the [implementation plan](../superpowers/plans/2026-12-10-graphics-v2-stage7-libgfx.md) build them.
- **Porting is not extending.** Making an existing call work under the V2 driver is compatibility. The V2 driver's queue (Stage 7 Task 7) is that: `gfx_queue_begin`, `gfx_queue_add` and `gfx_queue_submit` for the programs that call them today, such as the GUI. A correction that the identity rule of §7 needs, or a defect fix, is not an extension either.

### 10. Amendment: two libraries, chosen at link time (owner, 2026-12-11)

Decided by the owner on 2026-12-11. It amends §7 ("Programs call only libgfx, so they run unchanged on either device") and §9 ("Tasks 8 to 12 build them").

- **Two libraries.** A program links exactly one graphics library, never both:
  - the **V1 library**, LIBGFX with the frozen calls of §9. It keeps two drivers: the V1 driver on a V1 machine and the V2 compatibility driver on a V2 machine. Every program written today links it and runs unchanged on either device.
  - the **V2 library**, the V2-native interface. It has one driver. On a V1 machine its open fails with an error and nothing else runs.
- **One support line each.** The V1 library receives compatibility work and defect fixes only. New graphics features go only into the V2 library. Neither library carries a second copy of the other's interface.
- **Shared code is private.** Both libraries are static. They may share the V2 driver's internal code at build time (batches, commits, uploads, residency), but not an interface.
- **What Stage 7 builds where.** Tasks 1 to 11 of the [implementation plan](../superpowers/plans/2026-12-10-graphics-v2-stage7-libgfx.md) are V1-library work: the V1 calls, including scenes, residency, row tables and scene sessions, on the V2 device. Task 12 starts the V2 library with assets and list mode. The V2 library's later work (a retained command list, replay of a held program's drawing, and a flip-completed interrupt) is designed after Stage 7.
- **V2 is immediate, V1 is persistent.** A V2-native program submits its scene every frame, so nothing it draws needs restoring after another program has had the screen; only resources it uploaded do, and the V2 library reports them lost. A V1-style program draws onto pages that keep their pixels, so the V1 library keeps what it needs to restore them. The kernel saves no graphics pages for either.
- **The kernel links neither** (Stage 8 ruling K1). It drives the device through its own device layer.

### 11. Amendment: the V2 library, the publication interrupt and holds without a save (owner, 2026-12-11)

Decided by the owner on 2026-12-11. It amends §6 item 8 ("The first version exposes only
frame start and publication"), §10 ("designed after Stage 7", and "replay of a held
program's drawing" among the V2 library's later work) and the Consequences entry "Kernel"
("Graphics save, lend and resume move pages with Blitter VRAM-to-VRAM copies").

- **The V2 library is immediate.** A program keeps a list of raster commands and submits it
  every frame. Each command rasters whole or not at all; a text command's glyph count may
  grow, and a string is one command. The library keeps no picture, and nothing a program drew
  is restored for it. Its design is
  [the V2 library design](../superpowers/specs/2026-12-11-v2-library-design.md), and its
  contract is `spec/abi/libg2-v1.md`.
- **A publication interrupt.** The device raises interrupt source 10, FRAME_PUBLISHED, in the
  tick that publishes a frame. Source 9, FRAME_START, stays. Publication is when the device
  can take the next commit, so the kernel enables source 10 and wakes graphics waiters on it,
  and the library commits when it wakes. Peripherals v14 specifies the edge.
- **The kernel saves no graphics memory.** A hold raises the graphics epoch and sends the held
  event. A resume raises it again. Whenever the screen passes to a task that was not showing
  it (a resume, a hold, a borrower's return), the kernel publishes one bind frame for that
  task's raster mode: both back pages filled with colour 0 and both pairs flipped. At a resume
  it also writes black to entry 0 of both palettes, so a resumed program shows black. The
  kernel copies no page, bank, palette or TRAM and reserves no VRAM. "Saves nothing" means
  graphics memory: the hold keeps the borrower's seven display registers (MODE, RASTER and
  the five presentation registers), as the kernel already keeps them at every claim, which is
  how it knows the raster mode to bind.
- **A lender keeps running** while its screen is lent. The V2 library tests ownership and the
  epoch with interrupts off before each of its device writes, so a lender writes nothing to a
  borrower's device.
- **Replay is the V1 library's.** §10 listed "replay of a held program's drawing" among the
  V2 library's later work. That is struck: the V2 library replays nothing, and the V1 library
  restores a V1-style program by its own design.
- **Lost resources.** After the epoch changes, the V2 library reports `LOST`: everything the
  program uploaded or wrote to graphics memory is gone, and the program sends it again.
- **Interrupts off.** A call that would have to wait for a frame returns busy. A committed
  frame runs to completion and is never cancelled.
- **`BlitWait` on a V2 machine** is a compatibility wait for a quiet device: no frame in
  flight, no commit validating or pending, no upload draining. It is bounded and returns busy
  where it cannot wait.
- **Stage 8 is V2 only.** The kernel gets its device layer, the epoch and the waits. The GUI
  and `vector.c` get V2-library builds, so a V2 machine boots, runs its consoles, the GUI with
  text and pixel panes, pane programs, and lends, holds and resumes the screen, with no V1
  compatibility layer. Programs that open a LIBGFX hardware session (the Lisp device's GFX
  family, `copblit.c` and its users, the games and examples) and the GUI's scene panes stay
  V1-library work until a V2 build or a V2 scene interface exists. The V1 library's port
  continues separately.
- **Release and debug builds of the V2 library** (owner decision 2026-12-12). Command validation
  is a debug feature: `LIBG2.O` trusts the program's commands and reports the device's refusal
  of a bad list with its code and the command's index; `LIBG2D.O` checks every command first.
  Both keep every ownership, epoch and capacity bound, so neither writes outside the owner
  part. See [LIBG2 v1](../../spec/abi/libg2-v1.md#release-and-debug-builds).

## Not decided here

- **The CPU pool clock:** 96 MHz or 128 MHz.
- **The TRAM size of the first FPGA build** above the guaranteed minimum.
- **The constants:** the cost-model constants, the upload drain rate and the refresh deadline.
- **The specifications:** the pixel-processor and command-list encodings.
- **The download window.**

## Consequences

**Specification versions.** New versions of these, each written with its implementation:

- bus memory (the new map and the CPU pool timing, including the refresh rule);
- peripherals (the upload window, command banks, `COMMIT` and frame controls);
- snapshot format (TRAM, the bank sets, upload state);
- the C/Odin ABI;
- libgfx.

**Breaking changes.**

- **At the cut-over,** every program and image that touches graphics memory or V1 registers directly breaks. The owner's policy is that new native ISA versions need not run old images, and no third-party code exists.
- **Before it,** the porting work is to move every direct access behind libgfx. Ported programs run on the V1 device as they do today.
- **During the transition,** the emulator, the C17 model, the tests and snapshots carry both devices and the configuration that selects between them. `make test` runs the libgfx suites against both.

**Kernel.**

- Graphics save, lend and resume (ADR 0028) move pages with Blitter VRAM-to-VRAM copies instead of CPU copies.
- The Blitter queue's descriptors move from scratch to the command banks.

**Capacity and speed.**

- The guaranteed TRAM (64 KiB, about 2,048 4bpp tiles) holds far less than V1's 256 KiB of tile RAM. Large games stream from VRAM, and libgfx manages that and makes use of larger TRAM when the hardware reports it.
- CPU-drawn full-screen content is slow to upload. The GUI composes panes with uploads of damaged rectangles plus VRAM copies.

**Measurement before the cut-over.** The V2 device replaces the V1 device only after these are measured on a MiSTer:

1. the CPU pool's window margin;
2. the DDR3 latency tail under Linux and scaler load;
3. whether the TRAM fits in block RAM;
4. the pixel processors' timing closure.

The V2 device must also reproduce V1 frames byte for byte through libgfx, checked against the V1 device as the differential oracle.

**Research and sources.**

- [MiSTer SDRAM controllers](https://github.com/MiSTer-devel/SNES_MiSTer/blob/master/rtl/sdram.sv)
- [PSX DDR3 use](https://github.com/MiSTer-devel/PSX_MiSTer)
- [Minimig RTG](https://github.com/MiSTer-devel/Minimig-AGA_MiSTer)
- [DDR3 latency counters](https://github.com/alphanu1/SegaModel3_MiSTer/issues/2)
- [FPGA verification](../fpga-and-verification.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
