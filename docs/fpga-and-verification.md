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

## Other hardware models

Use SystemC for a clocked reference integration model if it adds value during bus or peripheral work. Compare transitions at edges and keep combinational settle separate from retirement. Try HLS on a bounded component such as BYTE before considering control logic. Evaluate generated latency, area, reset behavior and I/O timing against the handwritten design. C remains the portable reference. [Accellera SystemC synthesis](https://www.accellera.org/activities/working-groups/systemc-synthesis)

## Differential contract

| Comparison | Observable state |
| --- | --- |
| Independent fixtures → C components | Boundary arithmetic, carry/borrow, full-width BYTE, class validation, old-state writeback, return to fetch |
| C CPU → Odin host | Scripted reset, tick boundaries, retire, halt, state inspection and deterministic reset/replay |
| C reference → SystemC and Verilator | Micro-PC, phase, latched control word and operands, flags, NPC, IR, DSP, RSP, TOS, NOS, stack-buffer and prefetch depth, bus request, fault and retire each edge |
| RTL → board | Same microcode image and vectors, register observations at matching edges and retire boundaries, bus handshakes when available |

Use expected vectors derived from the specification. Add seeded random streams and preserve failing seeds and stimulus. Export VCD from RTL for first-divergence diagnosis. A generic waveform dump is a later monitor feature. Version any image shared with an FPGA and compare its digest on both backends before starting. [Verilator tracing](https://verilator.org/guide/latest/exe_verilator.html)

## Implementation order

The order of comparisons below follows the build order. Steps 1 to 7 were first met on the v0 CPU. CPU v1 keeps each one and adds step 8.

1. Verify pure C ALU, BYTE and encoding behavior. Verify reset, store validation and sequencing with a hand-encoded fixture.
2. Run a named Odin boot microprogram through that ABI. Verify exact retirement order and the final scratchpad values through the monitor.
3. Add the host-side MCP proof of concept, with protocol initialization, discovery, reset, bounded edge execution, microinstruction step, inspection and errors.
4. Verify DISPATCH, micro-call/return and the standalone microassembler against independent edge fixtures and a portable assembled image. Use these fixtures for the first RTL comparison.
5. Compare the [Phase 2 memory bus](../spec/bus/memory-v1.md) against RTL, including wait edges, byte lanes, faults, and reset cancellation. Use snapshot replay to reproduce a transaction from the edge where execution diverges.
6. Run the [native instruction handlers](../microcode/native/stack.uasm) as the same control-store image on both implementations. Compare the native PC, data and return stack pointers, pair heap writes and the microclock trace. The Phase 3 pair demo provides a checked-in fixture, which halts after 85 clocks on v1.
7. Replay the [peripheral registers](../spec/devices/mmio-v5.md) at the bus boundary. Compare framebuffer, text-plane and glyph-plane scanout, FIFO ordering, timer expiry edges, the block transfer commit edge, stereo PCM frames and the edge that sets sound IRQ bit 5 and the edge that sets Blitter IRQ bit 7. For graphics, compare scene-buffer contents at publication, Copper latching and RGB, Blitter retirement and operand locks, page flips and the edge that sets vertical blank IRQ bit 6 before adding board-specific scanout and audio interfaces.
8. Compare the v1 pipeline, now with the interrupt input, vector 6 entry and the ABI v7 vector 7 entry: dispatch and retirement timing against the [bus timing table](../spec/microarchitecture/processor-v1.md#bus-unit-and-timing), stack buffer spill, fill and coherence write-back order, prefetch flush and poison, and the [snapshot v6](../spec/snapshots/format-v6.md) CPU block at every edge of a native program. The native performance checks (2 clocks per simple operation, 6 per `LIT`/`ADD` pair) give end-to-end bounds.

Current status is tracked in the [README](../README.md).
