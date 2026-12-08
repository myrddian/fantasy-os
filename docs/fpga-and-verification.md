<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# FPGA migration and verification

## First target

Translate the [CPU v1](../spec/microarchitecture/processor-v1.md) controller and datapath to handwritten SystemVerilog. The controller issues a microword per edge, so the control store needs a synchronous read that returns the next word on the following edge. A 4,096 × 64-bit control store holds 262,144 payload bits before implementation overhead. The dispatch memory is 1,024 entries of 13 bits, enough for a target below 4,096 and the unset sentinel 4,096. The A scratchpad is 256 words, the M scratchpad 16, and the micro-return stack 32 entries. Only the control store is synchronous block RAM ([ADR 0009](adr/0009-cpu-v1.md)). The A and M scratchpads, dispatch memory, micro-return stack and 64-entry data stack buffer are asynchronous LUT or distributed RAM, because the two-stage pipeline reads them on the execute edge. The 2-word prefetch queue is registers. Start with resettable registers for state the reset contract clears so reset does not depend on clearing block RAM at once. Test reset in each phase, entry writes at valid boundaries, fault suppression, stack spill and fill ordering, and prefetch flush on a matching bus write.

Check inferred memory type, port usage and timing after synthesis. An FPGA board is selected after evaluating available block RAM, external memory and peripheral I/O. The nominal clock rate remains a design target until place and route. [Yosys memory mapping](https://yosyshq.readthedocs.io/projects/yosys/en/latest/using_yosys/synthesis/memory.html)

## Text plane and interrupts

The [text plane](../spec/devices/mmio-v2.md#text-mode) is a scanout overlay and adds no CPU work. Text RAM (4,800 bytes for 80 × 30 cells of a character byte and an attribute byte) and font RAM (4,096 bytes for 256 glyphs of 16 rows) are two small block RAMs that the bus writes and the scanout reads. For each pixel the scanout divides the position into a cell (x / 8, y / 16), reads that cell's character and attribute from text RAM, looks up the glyph row in font RAM and selects bit 7 − (x mod 8). A set bit takes the foreground palette entry. A clear bit takes the background entry in text mode 1, or shows the framebuffer pixel in mode 2. The cursor is a rectangle comparison on the same cell coordinates. The two RAMs need a one-cell pipeline ahead of the pixel clock, and the boot font is loaded into font RAM at reset. The emulator draws the same composition in software and the monitor's frame export is the reference for it.

The [interrupt controller](../spec/devices/mmio-v4.md#frame-timing-submission-and-publication) has seven sticky PENDING bits, a 7-bit ENABLE register and an ACK register, which is a handful of flip-flops. The single `IRQ` line, `(PENDING & ENABLE) != 0`, is registered once before the CPU, which matches the emulator's one-edge delay. In the CPU the line is sampled at the NATIVE dispatch boundary and gated by the `IE` bit as [ADR 0010](adr/0010-phase5a-platform-and-compiler.md) describes, so the change to the CPU is one input and one state bit. Phase 5a grows RAM to 16 MiB and the medium to 8 MiB. Those are external memory on any board. The Phase 5a block RAM increase is the text and font RAMs above (8,896 bytes of payload). Compare the registered IRQ level, `IE` and the entry to vector 6 each edge against the C reference.

## Sound

The [sound device](../spec/devices/mmio-v3.md) accumulates 44,100 per 16 MHz edge and emits a stereo frame whenever the accumulator reaches 16,000,000. Time-multiplex the 16 sources over the 362 or 363 clocks available per frame. Place the 2 MiB private sample RAM in SDRAM owned by the sound core, with a bounded service time for at most eight playback point reads per frame. Complete same-edge port writes before reading those points.

The synth uses fixed-width phase, LFSR and envelope counters. An integer multiply-accumulate datapath handles level and pan, and three multiplies implement the state-variable filter update. Compare signed stereo frames, sample end positions and the edge that sets IRQ source 5 with the C model. Include a same-edge guest ACK and end event in the comparison.

## Graphics

The [DE10-Nano mapping](superpowers/specs/2026-11-26-graphics-design.md#fpga-mapping-de10-nano)
places both raster framebuffers, both scene buffers, tile RAM and both maps in external memory
(2,035,712 bytes, about 1.94 MiB). Block RAM holds the working and latched sprite tables (16 KiB),
the working and display scene palettes and raster palette (3 KiB), two 1,024-entry line buffers with
index and priority, and a small tile cache.

The C reference model builds the full back buffer atomically at SUBMIT in painter's order.
The planned RTL latches the sprite table and rendering registers at SUBMIT, walks the 128 descriptors
to determine acceptance under the sprite budget, then renders progressively into a priority-tagged line
buffer. Tile and map writes return ERROR while the renderer is busy, so both paths use the same
inputs. Match the guest-visible countdown and swap the scene buffers at the first vertical blank
at which the render is ready, including when readiness and vertical blank fall on the same edge.
Compare the visible buffer contents, published scene size and the latched presentation state.

Measure contention among CPU accesses, tile fetches, scene writes and scanout against the graphics
window's one-wait-edge contract. At 60 Hz the design estimates up to 47.2 MB/s for 1024 × 768 raster
scanout, 18.4 MB/s for scene scanout with line reuse at 2×, and 18.4 MB/s for scene writes. Validate
tile cache hit rate and render throughput on the Cyclone V. The 1024 × 768 output still needs a
choice between a 65 MHz pixel clock and MiSTer's framebuffer scaler path.

### Copper and Blitter

The two Copper domains latch at SUBMIT and vertical blank. Check list validation, ordered moves
on the same row, same-edge writes, palette baseline capture, and pixel identity between the
scanout implementation and `cons32_video_compose`. Add four 8 KiB Copper list banks to the BRAM
budget. The two private pages per raster and 256 KiB scratch use 2,449,408 additional external
memory bytes. A page flip publishes only at vertical blank after the Blitter has retired.
[Copper and Blitter design](superpowers/specs/2026-11-27-copper-blitter-design.md#fpga-mapping-and-timing)

The Blitter charges two 16 MHz edges per 16-bit transfer, with separate command and row overhead.
The scene engine and Blitter serialize their graphics-memory transfers. During a Blitter window,
the 16 MB/s transfer allowance combines with peak scanout demand of about 80.47 MB/s on a
1024 × 768 timing profile with a 1× scene, up to 32 MB/s of CPU payload and up to 16 audio bytes
per 362 or 363 edges. Budget about 129.2 MB/s over the peak line window. The 130 MB/s service
target is net of refresh and turnaround. At 120 MB/s, provide approximately 92 KiB of extra
prefetch capacity for the 480-line peak window or provide separate memory service. Validate these
assumptions against measured short-window service, CPU deadlines, audio and row setup on the target.

### Reference benchmark

`make bench-video` runs 60 samples of each workload. Both exercise the full scene and sprite sample
budgets. The extended workload uses 1,023 MOVE entries and an END in each Copper list, then runs a
full 1024 × 768 colour-key copy on the hidden draw page. Source and destination select the same
page. One byte in each row matches the key. The benchmark checks retirement and the deferred flip
before composing the published frame.

The results below are medians of three runs on 27 November 2026 in macOS 26.6.2 (25G83) arm64,
using Apple Clang 21.0.0 at `-O2` and Odin `dev-2026-06:285f6d87b`. Host time measures the SUBMIT,
START and composition calls. Device ticking and publication checks fall outside those measurements.

| Workload | Render edges | Blit edges | Host render | Host blit | Host composition |
| --- | ---: | ---: | ---: | ---: | ---: |
| Base scene | 175,616 | — | 3.557 ms | — | 0.860 ms |
| Copper and Blitter | 177,663 | 1,579,040 | 3.526 ms | 0.239 ms | 0.869 ms |

The extended render takes 11.104 ms of virtual time at 16 MHz. The full blit takes 98.690 ms of
virtual time across about six frame intervals. The host measurements exercise the C reference model.

## Sequencer and shared bus

The CPU remains the sole external master. CPU own, stack and prefetch requests share one
physical transaction latch with the four list channels. Keep a logical CPU retry record
when an eligible timed or critical transfer borrows the port. A qualified Blitter operand
lock returns `READY=0, ERROR=1` with zero payload and no endpoint side effect. The CPU retains
the request, lanes and wait count. On the borrowed transfer's completion edge, a surviving
CPU request reclaims the latch and presents on the next edge. Decode its address and lock
again without repeating the normal preamble. Ordinary waits keep the latch. The fast 640
raster can certify on its first response edge. The large graphics window first presents one
ordinary preamble edge. [Bus v8](../spec/bus/memory-v8.md)

| Resource | RTL allocation and check |
| --- | --- |
| List control and retry | Four channel state records and one suspended CPU record. Use one physical owner tag and charge each presentation to that owner. Lists, descriptors and source data remain in main RAM. Each channel holds a current pair, lookahead pair, four descriptor words and one COPY word, or 288 bits of working data per channel before control and counters. |
| PCM ingress | A 256 × 32 FIFO adds 8,192 payload bits (1 KiB), plus pointers, occupancy and flags. The producer ring remains in main RAM. Allow one accepted RAM word and one sample consumption on the same guest edge. Forward the accepted word when necessary to preserve enqueue-before-mix, including a sealed short clip's first sample. |
| Stage and publication | The 328-word staging bank adds 10,496 payload bits (1,312 bytes) and 328 logical coverage bits. Stage, working and displayed views occupy 31,488 bits (3,936 bytes) if all three use 32 bits per word, including the two views already present. Use parallel register enables, or bank selection with separate semantics for later working writes. A serial single-port RAM copy cannot publish 328 words on one edge. |
| Text and glyph rows | Reuse the scanout and write ports of text RAM (4,800 bytes) and glyph map RAM (49,152 bytes). Keep the read pipelines and read-during-write behavior independent of whether the producer is the CPU or a list. Glyph font RAM (32,768 bytes) is outside the system row destination. |
| Disk and Blitter scratch | Reuse the 512-byte disk sector buffer and legacy disk controller. Keep the protected Blitter descriptor prefix inside the existing 256 KiB scratch allocation. The guarded fetch consumes 24 halfwords on edges `2h+1`, `h=0…23`, through the Blitter's existing graphics-memory port. The CPU and list accesses use the shared bus. |

Publish the staging bank after ordinary Blitter and render advancement and before display
and Copper capture at the target blank. Arm before that blank and resolve any same-edge stop
or owned-queue failure before publication. The displayed view must survive a later CPU write
to the working view until the next blank. Check stage fan-out and the synchronisation between
guest edges and the scanout clock before selecting a register or banked layout. Live text and
glyph rows remain word transfers and use the existing scanout ordering. [Peripherals v12](../spec/devices/mmio-v12.md#vertical-blank-publication) · [System copies](../spec/devices/mmio-v12-system.md)

### Memory service and qualification

At 16 MHz, a shared RAM or large graphics request has one wait edge and one response edge
after issue. A subsequent request issued on that response can start presenting on the next
edge. This caps the shared 32-bit stream at 32 MB/s for that access pattern, including list
traffic. PCM consumes 176,400 main-RAM bytes per second at 44.1 kHz, with no smoothing
assumption for refill bursts. A 64-frame watermark represents about 1.45 ms of samples.
The legacy sound engine still needs up to 16 bytes of sample data every 362 or 363 guest
edges on its own path. Guarantee timely response to a critical refill during scanout, graphics
transfer and those legacy audio reads.

Let R be the first eligible issue edge. An outstanding ROM read can finish on R+2, allowing
a timed MMIO write to issue on R+2 and return READY on R+3. The critical-refill fixture includes
an older RAM read ending on R+1, a certified CPU retry at R+2, a timed write returning READY
at R+3 and a forced CPU retry on R+4. The next PCM read presents at R+5 and returns READY at
R+6. These paths fit the public 12-edge window, inclusive of R. The guarantee applies once
the job is eligible, with committed data available for PCM and an advancing machine. A
normal disk or row beat cannot extend either response window beyond the existing bound for
an outstanding access. [Bus service proof](../spec/bus/memory-v8.md#service-proof)

The earlier short-window graphics estimate combined 80.47 MB/s scanout, 16 MB/s for the
Blitter, up to 32 MB/s from the CPU's bus and about 0.71 MB/s of legacy audio. Sequencer
traffic consumes part of the shared 32 MB/s term. Descriptor fetches use the existing
16-bit graphics path at one halfword per two edges, a 16 MB/s local rate that also needs
its scheduled edges even if the average bandwidth fits. The asynchronous disk controller waits for its medium's response. Its
sector buffer absorbs the medium transfer; the subsequent CPU or list copy still consumes actual
bus grants. Include a shared backend's traffic in the board budget using its service policy.
[Asynchronous disk](../spec/devices/mmio-v13.md) · [System disk service](../spec/devices/mmio-v12-system.md#sector-buffer-to-ram)

Without competing traffic, the recorded normal-grant transfer segments take 640 edges for
a 128-word disk sector, 200 for a 40-word text row and 768 for a 128-word glyph row. Each
word needs two grants. Those counts exclude the disk countdown and driver work. A normal
grant requires an empty shared-bus edge, so these rates do not bound saturated latency.
Check normal queue service and measure useful CPU work separately from elapsed service time.

Before board qualification, measure the worst response window with refresh, row misses,
turnaround, legacy sound, scanout, Blitter and disk active. A separated main SDRAM and
graphics DDR3 layout is a candidate. Demonstrate the required ROM, RAM, graphics and
peripheral preambles, same-edge completion and issue, and exact descriptor-half availability.
Size outstanding buffers for that window and check FIFO mixed-port behavior, stage fan-out
and display clock crossing after synthesis and place and route. C component checks establish
the edge behavior. Port mapping, available media service and board clock closure still
need hardware evidence. [Sequencer design](superpowers/specs/2026-11-29-sequencer-design.md)

### Edge vectors and list conventions

The [sequencer vector guide](research/sequencer-edge-vectors.md) gives the bus projections,
initial fixture state, phase boundaries and expected audio, display and system-copy results.
Use it for C-to-RTL comparison on the same guest-edge count. Export both the presented
request and the newly latched owner when diagnosing divergence. Compare the channel event
and IRQ 8 on the completing edge, then the CPU's sampled IRQ on the following advancing edge.

Copper, Blitter and sequencer all use aligned little-endian records, ownership and validation.
The Copper uses row/target words and END in graphics banks. The linked Blitter descriptors
live in scratch and report queue completion through IRQ 7. The sequencer uses RAM pairs and
lookahead, explicit WAIT modes and IRQ 8. Inspection can share vocabulary for position,
wait, refusal and completion. Share authoring and inspection tools before considering a
common encoding, which would require a separate compatibility and timing decision.
[Common list conventions](../spec/devices/mmio-v12-system.md#common-list-conventions-and-acceptance)

## Block-RAM tally

The running tally of on-chip memory ([ADR 0028 Amendment 1 §A8](adr/0028-gui-session-support.md#a8-fpga-budget)), set against the reference board's M10K block RAM: the DE10-Nano's Cyclone V 5CSEBA6 has 553 M10K blocks of 10,240 bits, about 696 KiB. Figures are payload, before parity, pointers and flags. A block holds 1 KiB of payload in its 8-, 16- or 32-bit widths, so payload KiB rounded up is also roughly the block count, and the practical ceiling for byte-wide data is 553 KiB. External memory (RAM, framebuffers, scene buffers, tile RAM, the maps and graphics scratch) is not counted. Every later hardware ADR updates this table.

| Memory | Payload | KiB | Source |
| --- | ---: | ---: | --- |
| Text plane: text RAM, 80 × 30 cells of 2 bytes | 4,800 bytes | 4.7 | [Text plane](#text-plane-and-interrupts) |
| Font RAM, 256 glyphs of 16 rows | 4,096 bytes | 4.0 | [Text plane](#text-plane-and-interrupts) |
| Palettes: working and display scene palettes and the raster palette, whose entries 0–15 the text plane and glyph plane use | 3,072 bytes | 3.0 | [Graphics](#graphics) |
| Copper list banks, four of 8 KiB | 32,768 bytes | 32.0 | [Copper and Blitter](#copper-and-blitter) |
| Glyph map, 128 × 96 cells of 32 bits | 49,152 bytes | 48.0 | [Peripherals v10](../spec/devices/mmio-v10.md) |
| Glyph RAM | 32,768 bytes | 32.0 | [Peripherals v10](../spec/devices/mmio-v10.md) |
| Region table, 16 regions of 4 words, working and display copies | 512 bytes | 0.5 | [Peripherals v11](../spec/devices/mmio-v11.md#raster-regions) |
| CPU control store, 4,096 × 64 bits | 32,768 bytes | 32.0 | [First target](#first-target) |
| Sprite table and its latch | 16,384 bytes | 16.0 | [Graphics](#graphics) |
| Scene line buffers, two of 1,024 entries, if an entry is 16 bits of index and priority | about 4,096 bytes | 4.0 | [Graphics](#graphics) |
| Sequencer stage bank, 328 words (registers or block RAM, not yet chosen) | 1,312 bytes | 1.3 | [Sequencer and shared bus](#sequencer-and-shared-bus) |
| PCM ingress FIFO, 256 × 32 bits | 1,024 bytes | 1.0 | [Sequencer and shared bus](#sequencer-and-shared-bus) |
| Disk sector buffer | 512 bytes | 0.5 | [Sequencer and shared bus](#sequencer-and-shared-bus) |
| **Total** | **183,264 bytes** | **179.0** | About 26 % of 696 KiB, or 32 % of the 553 KiB byte-wide ceiling |

The seven memories ADR 0028 §A8 names (text plane and font, palettes, Copper banks, glyph map and glyph RAM, region table) come to 127,168 bytes, 124.2 KiB. The scene tile cache is not sized yet and is left out. The CPU's scratchpads, dispatch memory, micro-return stack and data stack buffer are LUT RAM ([First target](#first-target)) and are not counted here.

## Other hardware models

Use SystemC for a clocked reference integration model if it adds value during bus or peripheral work. Compare transitions at edges and keep combinational settle separate from retirement. Try HLS on a bounded component such as BYTE before considering control logic. Evaluate generated latency, area, reset behavior and I/O timing against the handwritten design. C remains the portable reference. [Accellera SystemC synthesis](https://www.accellera.org/activities/working-groups/systemc-synthesis)

## Differential contract

| Comparison | Observable state |
| --- | --- |
| Independent fixtures → C components | Boundary arithmetic, carry/borrow, full-width BYTE, class validation, old-state writeback, return to fetch |
| C CPU → Odin host | Scripted reset, tick boundaries, retire, halt, state inspection and deterministic reset/replay |
| C reference → SystemC and Verilator | Micro-PC, phase, latched control word and operands, flags, NPC, IR, DSP, RSP, TOS, NOS, stack-buffer and prefetch depth, bus request, fault and retire each edge |
| Sequencer C vectors → RTL | Presented and next latch owner, reply, CPU retry record, channel phase and progress, FIFO/mix, stage publication, system-copy writes and IRQ sample |
| RTL → board | Same microcode image and vectors, register observations at matching edges and retire boundaries, bus handshakes when available |

Use expected vectors derived from the specification. Add seeded random streams and preserve failing seeds and stimulus. Export VCD from RTL for first-divergence diagnosis. A generic waveform dump is a later monitor feature. Version any image shared with an FPGA and compare its digest on both backends before starting. [Verilator tracing](https://verilator.org/guide/latest/exe_verilator.html)

## Implementation order

The order of comparisons below follows the build order. Steps 1 to 7 were first met on the v0 CPU. CPU v1 keeps each one and adds step 8.

1. Verify pure C ALU, BYTE and encoding behavior. Verify reset, store validation and sequencing with a hand-encoded fixture.
2. Run a named Odin boot microprogram through that ABI. Verify exact retirement order and the final scratchpad values through the monitor.
3. Add the host-side MCP proof of concept, with protocol initialization, discovery, reset, bounded edge execution, microinstruction step, inspection and errors.
4. Verify DISPATCH, micro-call/return and the standalone microassembler against independent edge fixtures and a portable assembled image. Use these fixtures for the first RTL comparison.
5. Compare the [Phase 2 memory bus](../spec/bus/memory-v1.md) against RTL, including wait edges, byte lanes, faults, and reset cancellation. Use snapshot replay to reproduce a transaction from the edge where execution diverges.
6. Run the [native instruction handlers](../microcode/native/stack-v6.uasm) as the same control-store image on both implementations. Compare the native PC, data and return stack pointers, pair heap writes and the microclock trace. The Phase 3 pair demo provides a checked-in fixture, which halts after 85 clocks on v1.
7. Replay the [peripheral registers](../spec/devices/mmio-v5.md) at the bus boundary. Compare framebuffer, text-plane and glyph-plane scanout, FIFO ordering, timer expiry edges, the block transfer commit edge, stereo PCM frames and the edge that sets sound IRQ bit 5 and the edge that sets Blitter IRQ bit 7. For graphics, compare scene-buffer contents at publication, Copper latching and RGB, Blitter retirement and operand locks, page flips and the edge that sets vertical blank IRQ bit 6 before adding board-specific scanout and audio interfaces.
8. Compare the v1 pipeline, now with the interrupt input, vector 6 entry and the ABI v7 vector 7 entry: dispatch and retirement timing against the [bus timing table](../spec/microarchitecture/processor-v1.md#bus-unit-and-timing), stack buffer spill, fill and coherence write-back order, prefetch flush and poison, and the [snapshot v6](../spec/snapshots/format-v6.md) CPU block at every edge of a native program. The native performance checks (2 clocks per simple operation, 6 per `LIT`/`ADD` pair) give end-to-end bounds.

Current status is tracked in the [README](../README.md).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
