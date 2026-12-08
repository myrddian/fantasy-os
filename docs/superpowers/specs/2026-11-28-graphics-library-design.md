<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 graphics library design

**Date** 2026-11-28  
**Status** Proposed for owner review. The implementation and its delivery plan follow Phase 5e.  
**Common conventions** Proposed ADR 0020 covers guest libraries and their typed native bridge.

## Scope and baseline

LIBGFX supplies indexed drawing, surface transfers, text, damage tracking, scene setup and
Copper lists through the existing hardware. C and HolyC32 include the same declarations. The
later Lisp bridge calls the same guest code through typed signatures, and the subsequent GUI
uses these operations for its windows. Widgets, event routing, a GUI session, changes to scanout
and a second compositor are outside this delivery.

The source baseline is the Phase 5e worktree over `1b707d3`. Cached upstream main `92223b2`
adds the U3 utilities. Comparing the owning graphics and device sources across those revisions
found no graphics delta. Recheck the integration base before building the library. Peripherals
v6 retains the Copper, Blitter and page-flip behavior from v5, and bus memory v5 retains the
graphics windows from v4. Kernel v2 retains the cooperative graphics claim from v1. The Phase
5e trap guard does not handle arbitrary MMIO bus errors. [Graphics design](2026-11-26-graphics-design.md)
· [Copper and Blitter](2026-11-27-copper-blitter-design.md) · [ADR 0013](../../adr/0013-graphics-device.md)
· [ADR 0017](../../adr/0017-copper-blitter.md) · [Peripherals v5](../../../spec/devices/mmio-v5.md)
· [Peripherals v6](../../../spec/devices/mmio-v6.md) · [Bus memory v4](../../../spec/bus/memory-v4.md)
· [Kernel graphics ownership](../../../spec/abi/kernel-v1.md#graphics-device-ownership)
· [Kernel v2](../../../spec/abi/kernel-v2.md) · [Kernel v3](../../../spec/abi/kernel-v3.md)

## Sessions and presentation

The owner selected buffered 1024 × 768 as the default. Explicit requests select buffered 640 × 480 or
direct CPU drawing at either resolution. The library owns one selected raster per session.
Draw operations address its mapped raster. In buffered mode this is the hidden page and a
flip is the publication boundary. In direct mode raster writes appear as they occur and
`gfx_present` waits for the next vertical blank without a flip.

`gfx_open` validates the mode, calls `GraphicsAcquire` and reports the kernel result unchanged
on refusal. The claim and library instance belong to the calling program's owning kernel
task and its lifetime. Keep graphics session state in that task's linked instance. The ELF
public names support static linking. The instance cannot be called through a cross-program
shim or retained code after the owner exits, including by a new task with the same numeric ID. A sibling thread cannot operate the
session. The kernel allows repeated claims by one task, so use one instance and coordinate
any raw MMIO within the task. A numeric TaskId is a validation aid within this lifetime
contract.

Open saves the working controls that the kernel saves and issues GRAPHICS_RELEASE. Sample
FRAME after that write and observe a subsequent blank with inactive buffered routing and
display Copper before assuming the preceding owner's effects are disabled. Allow admitted
work to retire before touching its surfaces. Request the new routing only after the release
boundary, and observe that routing latching before drawing. Record the live private front and
flip count for the session and initialize the page damage state and clip rectangle to the full
raster. Opaque text mode can be kept during application initialization until the first prepared frame
is ready. At 1024 × 768 the text plane is unavailable. At 640 × 480 the default view for the
open session is raster-only, with an explicit mode choice if the caller wants the text overlay.

`gfx_present` fences earlier work. Under saved IE, confirm that RASTER and the active and
requested modes match the session, no flip is pending and the selected raster front is the
expected one.
Only then record the selected flip count and front as this request's epoch and write the
flip command. The draw page stays sealed until publication. Poll the same routing, pending
bit, front and count, and re-read the count around a status sample to reject a sample split
by publication. An unchanged count with its pending bit held means continue waiting.
An increment of exactly one modulo 2^32, cleared pending bit and exchanged front means
publication succeeded. A missing pending bit without that increment, inconsistent counter
or front, or observed mode change returns a conflict. This checks the state the device
exposes. Raw writers must still coordinate with the session. The previous front becomes
the new draw page with its old contents intact. A later buffered session must treat both
pages as damaged because the hardware retains their contents. A flip, scene
publication and display Copper latch are hardware events with separate conditions. A series
of calls provides no promise that those events all share the same blank.

`gfx_close` issues GRAPHICS_RELEASE in its first protected batch, before waiting for an
admitted blit. The write cancels a still-pending flip before that edge's retirement and
blank processing. This cannot undo a flip already published before the release write.
Discard any unissued work and drain accepted transfers before freeing their scratch
storage. Restore the saved working display controls and observe a blank after the
restoration. Invalidate session handles at completion. In Lisp, close takes over the
same progress slot. Its first bounded step issues release, and later steps wait for drain
and restored routing without blocking the world. On the current kernel the cooperative
claim remains with the task until task exit even after a close. If ADR 0020 accepts an
owner-checked kernel release, close can use it after the same drain and restoration without
changing the API. On exit, kill or
trap the existing kernel cleanup restores the seven working display registers independently
of the library. It cancels pending flips and leaves admitted blits to finish as specified.
Raw video memories and palette edits survive task cleanup. Demos use Copper palette effects
or leave the shell's raster palette entries intact. A later restoration guarantee for palette
writes on task death would require an explicit kernel decision.

## Drawing and surface data

- The raster surface and scratch bitmap handles are logical objects. The public API does
  not return MMIO addresses, expose the hidden front page or accept arbitrary device addresses.
  Scene tile, map and sprite uploads have their own typed, bounds-checked entry points.
- Coordinates and line endpoints use signed values in `−32768..32767`. Dimensions are
  unsigned and at most 1024 × 768. A zero-sized clipped operation succeeds without writes.
  Clip rectangles are half-open and intersect the target extents. Rectangle outlines draw
  the perimeter once, including degenerate one-pixel widths or heights. Lines include both
  endpoints. Normalize endpoint order lexicographically and use the integer Bresenham
  tie rule with the two inclusive tests `2*error >= -dy` and `2*error <= dx`. Clipping
  preserves the visible subset of that same path. Checked range bounds keep sums, differences,
  products and address calculations inside the cons32cc 32-bit subset.
- Pixels, thin spans, lines and small fills use validated CPU stores. Aligned words are used
  where the byte lanes cover exactly the desired pixels. Large buffered rectangles use
  Blitter fill. The CPU/Blitter crossover is an internal policy based on measured guest
  clocks including setup, row count, alignment and call overhead. Direct raster fills and
  transfers use the CPU because direct framebuffers cannot be Blitter destinations.
- Copies and colour-key copies preserve paired coordinates when either end is clipped.
  Exact framebuffer bases, signed XY and zero stride describe raster operands to the
  device. Scratch operands use their validated byte offsets and positive strides.
  Opposing overlap directions preserve pre-copy bytes. If extending the API to permit
  distinct views of the same storage, reject bounding-interval overlap with unequal
  strides before submission, matching the Blitter. Explicit reference fixtures compare
  direct CPU and buffered paths where either is legal.
- Palette operations read and write working RGB24 entries. A live raster palette can take
  effect immediately, and scene palette and display Copper use the device's blank latches.
  A palette getter reports the working RGB24 entries.
  Local clipping and damage are library state, separate from hardware presentation clipping.

### Scratch memory and font

Reserve two fixed 32 KiB atlas slots in the 256 KiB scratch window. A 192 KiB first-fit arena
holds caller bitmaps. A bitmap allocation records its bounds, stride and storage length in a
bounded table. Return opaque positive generation-tagged handles representable by a Phase 5e
fixnum. Keep a generation across close and reopen in the same loaded program. Do not reuse
a wrapped handle. Exhaustion returns a space error without changing live allocations.
Stale, invalid and double-freed handles fail validation before touching the device. A C
handle is scoped to its issuing instance and session, and the bridge enforces that scope
for Lisp resources. Blit locks are per physical surface, so different handles on scratch
still share one lock.

A RAM upload names the bitmap, a byte buffer, total length and row stride. Validate the
complete footprint before the first store. A source byte object does not become a hardware
source until copied to scratch. Tile and map uploads similarly guard their region, arithmetic
and render lock. The optional block primitives may accelerate validated bounded batches when
their ISA contract is available. The library's API and completion conditions stay the same
with scalar transport.

Text takes glyph bytes plus an explicit length. Glyph code (i) names font RAM's row-major
8 × 16 glyph (i), with the high bit on the left. A glyph byte is a font index and retains
its meaning in C, HolyC32 and Lisp. UTF-8 parsing and control-character handling belong to the
caller. Font replacement requires an explicit cache refresh. Use aligned 8-byte atlas rows.
Populate each colour slot lazily by glyph from font RAM. A slot uses index 0 as its key unless
the foreground equals 0, in which case it uses 255. Retain the two most recently used colours
with deterministic tie-breaking. Text changes no palette entries. A short or cold run may
use CPU glyph writes. Hot transparent text uses colour-key copies, and opaque text can fill
its clipped background once for a whole run before drawing glyphs. Scope cache work into
bounded operations and check the scratch lock before updating any slot.

### Damage per buffered page

Because flips exchange private pages without copying, a redraw of changed content must reach
both pages. Expose damage marking, bounded enumeration and acknowledgement for the current
draw page. A logical content change adds the clipped region to each page's pending damage.
A draw repairs one physical page. Acknowledging the current enumeration clears only the
repaired page and generation. A new mark or intervening flip makes the old acknowledgement
invalid without dropping work. Direct mode needs one set. Initialize every set with full
damage once per session. Use 32 rectangles per set, merging overlaps and conservatively
joining the set into a bounding rectangle at capacity. The caller redraws the content for
each region and requests publication. Damage tracking stores geometry and never copies a
front image or automatically redraws another page. Callers mark logical changes explicitly and acknowledge redraw stores as repairs.

## Safe dispatch, waiting and errors

Concentrate every graphics access in a library backend. Before a CPU batch, read the relevant
Blitter busy, renderer state, pending flip, buffer routing and Copper selector state. A
write to tile or map memory also waits for the renderer to be out of busy. SUBMIT waits for
Blitter idle and renderer idle. START waits for Blitter idle and allows a renderer in ready.
A sealed raster waits for flip completion. A display bank stays unavailable if currently
effective or already requested for the next blank. On the old hardware use a short critical
section with saved IE around the final checks and the guarded MMIO sequence so another
kernel task cannot race a check during that batch. Recheck after re-enabling interrupts
before the next batch. Check both active and requested routing, reject a pending seal before
starting a CPU raster batch, and carry the expected flip count through a multipart draw.
Device progress can still occur across guest instructions, so unavailable or changing routing
is a wait or a conflict before a transfer, and a display bank due to become active during the
batch is skipped. Never wait or call the scheduler inside the
section. Measure worst-case IRQ-off cost and split uploads and CPU draws into bounded
batches, including aligned block instructions. Raw clients that intentionally change the
configuration between batches can cause a returned conflict. They do not participate in the
library's drawing ownership.

The sync API polls FRAME or the completion predicate and calls `TaskYield` between pending
checks on the current kernel. On the timing foundation it can use the reviewed frame wait
and precise alarm services through the same backend. Test completion predicates before and
after each wait. A relative next-blank service can resume a frame later after preemption.
Returning later does not change the publication edge. Capture timing from guest counters
and frame/flip sequence values, with the timing foundation's stated wrap contract.

The refusal foundation can add per-task diagnostic checking to the same backend while
retaining preflight. A refused batch cannot report success. Do not clear the caller's latch or
flip strict mode around library calls. Detect a completed batch through explicit command
status, established preconditions or an approved refusal observation primitive. A saturated
count or an unchanged sticky first-kind field cannot establish success. An unexpected
refusal reports a device failure and its qualified diagnostics. An unexpected real bus trap
remains a programming fault. Use the selectors, trap codes and exports defined by the
shared fault API.

## ABI and logical Lisp processes

Use the same `<cons32_gfx.h>` for both languages and the FAT v2 path
`/SYS/INCLUDE/cons32_gfx.h` on the guest. Public calls use the existing C calling convention.
Use fixed word-sized signed or unsigned scalars and explicitly sized byte buffers or aligned
word outputs. No records passed by value, variadic calls, callbacks or borrowed pointers
returned by the library. Public calls validate arity at the language boundary and domain,
geometry, buffer length and handle ownership before device writes. Use 0 for success, named
negative statuses from the common convention for failures and a named positive pending
result for progress calls. Keep argument and output storage untouched on validation errors.
An unforeseen runtime conflict after a completed batch can leave that batch visible in direct
mode or staged in the draw page. There is no automatic retry of admitted work.

| API family | Proposed functions and data conventions |
| --- | --- |
| Session and frame | `gfx_open`, `gfx_close`, `gfx_present`, `gfx_wait_frame`. Pass mode and flags as words and use a typed output for a frame or flip count. |
| Raster and palette | `gfx_clip`, `gfx_pixel`, `gfx_hline`, `gfx_vline`, `gfx_line`, `gfx_rect`, `gfx_fill`, `gfx_palette_set`, `gfx_palette_get`. Pass coordinates, dimensions and palette indices as scalars. |
| Bitmaps and text | `gfx_bitmap_alloc`, `gfx_bitmap_upload`, `gfx_bitmap_free`, `gfx_blit`, `gfx_blit_key`, `gfx_text`, `gfx_font_reload`. Pass typed handles and byte buffers with explicit lengths. |
| Damage | `gfx_damage_add`, `gfx_damage_read`, `gfx_damage_ack`. Use aligned 32-bit coordinate words and return the generation through a typed output. |
| Scene | Tile and map uploads, background and presentation settings, sprite descriptor upload, submit and publication fence. Use fixed typed buffers and validate public bit fields. |
| Copper | Begin, append MOVE, commit and disable per domain, with scalar line/target/value. The emission path builds END and selects a bank after validation |
| Fixed point | Signed 16.16 turns, sine and cosine, checked affine matrix helpers, and sprite bounds for the same hardware math. Return wide raw words through typed outputs |

Ordinary C/HolyC32 calls wait to finish. Public progress forms for potentially long operations
share one active slot per session with the synchronous forms. Begin validates the request and records scalars, sizes and owned state. Step polls the
device and performs at most one bounded CPU batch or submits a single hardware command.
For a streamed RAM buffer, progress requests a required offset and length, then accepts
that bounded slice for one step. There is no command queue. A progress result identifies immediate work or
waiting for a specific guest predicate. Flush, finish or cancel through that slot before
starting another operation. Cancellation abandons unissued work, fences a submitted blit
before freeing its storage and leaves an accepted flip to complete unless the whole session
is closed. A canceled draw never issues a new flip on its own.

One signature-driven C bridge checks integer or exact fixed-point types, sizes, directions,
alignment and logical resource ownership. It marshals C words in their declared order and
uses the existing native-call ABI. A raw unsigned count or fixed-point word wider than a Lisp
fixnum is not truncated or exposed as a forged object. Use an exact typed word result or a
four-byte little-endian transfer according to the common bridge convention. Colours, pixel
coordinates and positive generation-tagged handles fit the current fixnum range. For byte
vectors, validate read/write access, bounded slice and minimum footprint before borrowing
storage. Align word outputs using a bounded bridge buffer when the original byte slice is
unaligned. Copy outputs back on defined success. Keep the owning Lisp object rooted through a
checked resource table. A progress step reborrows only the prescribed slice while it
executes, after verifying the resource identity, access and range again. Release that
borrow before returning to the dispatcher. Requirements that outlive a step use owned
non-Lisp staging. Neither a library progress slot nor the bridge's persistent state
contains a Lisp heap pointer. There are no per-function handwritten Lisp wrappers.

A Lisp world is one kernel task with many cooperative logical processes. Bind a graphics
session lease to the logical process or world-side owner, so sibling Lisp code cannot step
another process's operation without an explicit handoff. A process park for progress leaves
its peers and the REPL runnable. Only the world dispatcher may enter a blocking kernel wait
when no work is runnable. Before saving a Lisp band, drain or cancel transient work and close
the session. A live context, surface handle, borrow, deadline or raw pointer cannot persist
in that image. Reopen on session restore and rebuild scratch from Lisp-owned source data.
[Phase 5e Lisp world](2026-11-27-lisp-world-design.md#native-compiler-frames-and-live-processes)
· [Lisp values](../../../spec/lang/lisp-v1.md) · [C calling convention](../../../spec/abi/c-calling-v1.md)
· [HolyC32](../../../spec/lang/holyc32-v1.md)

## Scene and Copper helpers

Tile upload uses a byte count that covers complete 32-byte tiles in 4 bpp format. Map upload
uses aligned little-endian 16-bit entries into exactly one 32 KiB map. Validate source and
destination footprints and retain old contents on rejected arguments. Stage and validate the
complete sprite descriptor, including the affine fields and bounds, before a sequence that
can publish it. Scene writes are serialized with scene submission in the library. The scene
fence waits for the publication counter to advance from the count sampled before SUBMIT,
with renderer-idle preconditions excluding an already pending scene. The display frame
counter alone cannot prove that a particular scene published. Thin helpers produce the
existing register values. The hardware remains responsible for tile sampling, priority,
sprite budget, affine rendering, scene palette latching and composition.
[Scene register formats](../../../spec/devices/mmio-v4.md)

Build a Copper draft in guest RAM, with sorted rows, at most eight MOVEs per row and at most
1,023 MOVEs. Validate selector domain, row and value against the hardware allowlist, and reserve
a slot for END. Numeric values always obey the selected register's mask and field constraints.
A partial or rejected draft is never selected. Commit copies the validated draft and END
into an available bank, then selects it. A scene selection takes effect at the next accepted
SUBMIT. A display commit is not a latch until vertical blank, and the display completion test
checks both the frame counter and effective selection. An empty draft is a valid empty list.
Disabling a domain clears its working selector. The emitter can make gradients and scrolling
through these MOVEs without reproducing line execution or raster composition in guest code.
[Hardware Copper contracts](../../../spec/devices/mmio-v5.md#copper-lists)

Use signed 16.16 turns and match the Phase 5e sampling convention of 1,024 positions per
turn, the lower sample within each position, nearest 16.16 value with ties to even and exact
cardinal points. Share an original deterministic integer table source where the build allows,
without changing the completed Lisp phase's sources for this library. Use unsigned 16-bit
limbs for checked fixed-point multiplication and assembly of wide intermediates. Reuse the
existing sprite-box arithmetic where it covers the same constraints. Validate fields before
quantizing or writing under the same affine policy as the device.

## Linking, demo migrations and proof

Compile independent C99 source files and merge them with `ld --library --export` in a fixed
order with an explicit public symbol list. Put the same bytes at `build/libgfx.o` and
`/SYS/LIB/LIBGFX.O`. C and HolyC32 callers list the object as an ordered extra input. The
existing default LIBC behavior and `--nostdlib` semantics stay intact. The kernel does not
export the library's drawing calls. Coordinate the Makefile, disk image recipe, documentation
and shared ABI before modifying those files. Verify the owning baseline and preserve U3's
system-image rules. [ELF and ld](../../../spec/abi/elf-v1.md#merged-objects)
· [ADR 0016 libc amendment](../../adr/0016-memory-layout.md#amendment-the-c-library-is-linked-into-each-program-2026-11-27)
· [LIBC delivery](../plans/2026-11-27-libc-m2.md)

The system COPBLIT demo migrates its fill, flip, wait, Copper and scene upload logic.
The indexed desktop example uses the library's direct option and retains its visual fixture.
Its current bare-metal target has no kernel graphics claim. Move the migrated demonstration
to an ordinary kernel-launched program and retain standalone raw hardware fixtures as the
device-contract tests. Keep the host entry target and compare a deterministic capture at a
documented guest publication checkpoint. Add a small HolyC32 demonstration drawing a
1024 × 768 panel, font title, filled shape and line. Keep the monitor and desktop comparison
at the same captured guest frame through the shared emulator compositor.

## Current measurements and test gates

The following numbers came from a temporary C probe linked against the existing hardware
reference library on 2026-11-28. For each accepted command it checked BUSY immediately,
remaining equal to one on the penultimate tick and zero after the final tick. These are
device edges, excluding guest setup and scheduling.

| Operation | Measured device edges |
| --- | ---: |
| Buffered 1024 × 768 fill | 792,608 |
| Buffered 640 × 480 fill | 311,072 |
| 8 × 16 atlas colour-key copy, even x | 416 |
| 8 × 16 atlas colour-key copy, odd x | 448 |
| Full 1024 × 768 copy in the existing video benchmark | 1,579,040 |

The existing benchmark also measured 177,663 Copper scene workload edges. A separate
bare-metal C loop writing volatile aligned 32-bit framebuffer words halted at 441,778
edges for 64 words and 446,002 for 128. Its marginal cost was 66 edges per word, distinct
from the roughly 31 edges per word in the historical native assembly band. Neither is an
API timing promise. At 31 edges per word a 1024 × 768 CPU fill would take 6,094,848
edges before extra work, about 7.7 times the measured hardware fill duration. A full
128 × 48 text grid at 416 edges per glyph takes 2,555,904 Blitter edges before setup,
roughly 9.6 frames. Use damage-based redraw to limit refills. Profile real guest setup, cold and hot text, blit crossover cases, dirty redraw,
interrupt masking, staging, wait overhead and later block operations before pinning
internal thresholds.

Run hand-computed fixtures for all clipped edges, signed extremes, line octants and tie
cases, direct CPU and buffered fills, overlap orders, keyed copies, foreground index 0,
font refresh, atlas replacement, out-of-space and stale handles, and paired-page damage.
Verify tile/map/palette and Copper bank latch boundaries, malformed draft rejection,
precise Blitter/fence behavior, sealed-page safety, partial work cleanup, the hostile
preemption interval, and inherited device locks after an earlier owner's exit. Cover open
before the previous release blank, close with a still-pending flip and a multiframe blit,
canceled or replaced flip epochs, rejection of cross-task calls, and a recycled task ID
receiving a fresh instance with no path to the retired live state. Run busy
draws on current preflight and eventual refusal backends, check that no task crashes,
and check that incrementing a pre-existing or saturated latch is handled honestly.
Compare the same guest bytes through C, HolyC32 and the generic Lisp bridge. In the
bridge test, a long fill, frame wait or close runs alongside a responsive REPL and music
worker. Force collection and task interleaving between streamed progress calls to verify
per-step reborrow. Verify world re-open after quiescent band save and stale handle rejection.

Exercise the actual guest CC/LD flow and compare the resulting program and disk library
bytes to host builds. Capture the same frame in the monitor and desktop. Run `make test`
before every commit and `make test-desktop` when desktop code changes. Run `make test-all`
once on the delivery candidate before offering it for merge. `make test-selfhost` is
reserved for a separate explicit request. The drafting and the device probes are current
evidence. Library, bridge and demo tests are delivery requirements.

## Owner decisions before freezing the public contract

| Decision | Recommendation | Consequence to confirm |
| --- | --- | --- |
| Default raster | Owner confirmed buffered 1024 × 768. Keep explicit 640 × 480 and direct options. | Buffered callers publish explicitly and repair both retained pages when damaged. |
| Text colour and font | Two lazy atlas colours, transparent or opaque runs, indexed glyph bytes. | A third colour evicts an atlas deterministically. Font changes require refresh. |
| Scratch | 64 KiB reserved for the atlases and 192 KiB allocated through checked bitmap handles. | Large uploads must split into bounded surfaces when the area will not fit. |
| Completion | Synchronous default and a single nonqueued progress slot for long operations. | Lisp peers remain runnable, and one graphics caller owns progress until completion or cancellation. |
| Ownership on close | Restore controls and use a common owner-checked release if approved. | With today's kernel, close retains the claim until exit. Palette edits survive forced cleanup. |
| Linking | Explicit extra object and one `cons32_gfx.h` for C, HolyC32 and bridge metadata. | A linked program opts into the library and gets no new default-link requirement. |

Review the shared ADR 0020 status and buffer conventions, the refusal observation
contract and the timing wait contract with the other deliverables. These choices are
proposals. Owner agreement precedes the versioned guest API, implementation plan and
code.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
