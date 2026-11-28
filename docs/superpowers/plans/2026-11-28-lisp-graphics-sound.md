# Lisp graphics and sound implementation plan

- [Delivery graph and review ledger](2026-11-28-lisp-graphics-sound-delivery.md)
- [Phase 5e verification](2026-11-27-lisp-world-verification.md)
- [Proposed guest library convention](../../adr/0020-guest-device-libraries.md)
- [Native block, refusal and timing design](../specs/2026-11-28-native-blocks-device-refusals-precise-waits.md)
- [LIBGFX design](../specs/2026-11-28-graphics-library-design.md)
- [LIBSND design](../specs/2026-11-28-sound-library-design.md)
- [Native ISA v5](../../../spec/isa/native-v5.md) and [kernel v3](../../../spec/abi/kernel-v3.md)

This follow-on gives the Lisp world access to the graphics and sound devices through the same
guest libraries used by C and HolyC32. The GUI follows the Lisp graphics and sound acceptance
check. Start from the Phase 5e merge on GitHub `main` at `ec51a9a`, which includes U3 and the
bounded verification. The production compiler rebuild remains an explicit test for runs that
require the full cold proof. [Phase 5e PR](https://github.com/myrddian/fantasy-os/pull/17)

The library and platform work can proceed in parallel once the relevant interfaces are agreed.
LIBGFX and LIBSND start on v5.0 with checked scalar I/O and existing guest timing. The shared
v5.1 improvements address workloads both libraries expose and stay usable outside either
library. The integrated Lisp acceptance check exercises the v5.1 paths together.

| Shared improvement | Why graphics and sound bring it forward | Library bring-up |
| --- | --- | --- |
| Block operations | Large raster and scratch transfers and sample RAM uploads share a need for higher throughput. LIBC and Lisp byte-vector operations also benefit. | Use scalar transfers behind the same APIs. Adopt the block paths after their chunk, overlap and fault behavior is verified. |
| Recoverable device refusals | More device traffic brings out busy and lock races. One per-task mechanism lets both libraries report recoverable refusals. | Use ownership and bounded readiness checks. Verify flagged refusals under contention on v5.1. |
| Precise kernel waits | Presentation, tracker deadlines and sound-end events all need guest-timed waits that leave the Lisp world responsive. | Use yielded frame polling and the existing scheduler tick. Adopt frame, alarm and sound-event waits once the kernel contracts are verified. |

## Stage 1 · Pin the shared contracts

- Preserve M2’s per-program libc and page ownership and U3’s shell and help coverage when
  integrating shared build, kernel and system-disk changes. Phase 5e’s merge checks establish
  the baseline for these interfaces.
- Write the processor, native v5, kernel and library proposals. Allocate encodings and context
  selectors together. Preserve native v5 `PAIRSET` at `0x3D`, selectors 8–10 and reason 13.
  Verify the space for both block forms and the new selectors in the assembled microstore.
- Define one guest library linking convention and one typed Lisp call contract. Specify integer
  width, 16.16 values, buffer bounds and lifetime, ownership, errors and behavior across a band
  save. Record the consequential LIBGFX and LIBSND decisions with the owner.

**Exit check** Independent reviewers have approved the contracts and can build a fixture on the
pinned platform. The owner has agreed to any open public library behavior that implementation
depends on.

### Implementation decisions

- The first implementation follows the reviewed remaining-count stack effect for block
  operations. A completed transfer returns zero. A flagged refusal returns the units still
  outstanding so port writes can resume at a known boundary.
- Strict reason 14 can recover at a guarded device leaf with an exact approved PC and reason.
  The usual library path reports flagged refusals through its signed status contract.
- Library shutdown restores or stops the device and retires the session handles. The cooperative
  kernel claim has the existing task lifetime. Use explicit library objects, the graphics atlas
  and scratch budgets in the proposal, and one active progress slot per graphics session.
- Keep one MOD core. A new sound owner starts with an empty sample allocation directory.
  The owner’s v5.1, buffered 1024 × 768, and in-memory effects decisions apply throughout delivery.

## Parallel work · Deliver the native and kernel services

- Add `MOVEW`, `MOVEB`, `FILLW`, `FILLB` and `OUTW` in native v5.1. Specify short aligned forms,
  chunk limits, overlap, operand progress, fault rules and exact edge counts. Verify mid-copy
  preemption, chunk stepping and old image behavior. Expose the operations through C, HolyC32 and
  typed Lisp entry points. Measure libc copy, move and fill throughput against the current loops.
- Add the bus `REFUSED` response and shared CPU handling. Classify each device condition, retain
  fatal handling for address and alignment errors, and verify the result and timing of refused
  reads and writes. Save the refusal latch per task and expose its fields in snapshots, MCP,
  debugger inspection and strict fault reporting.
- Expose the cycle counter through the agreed context selectors. Add kernel alarm multiplexing,
  deadline and relative sleeps, frame waits and sound end waits. Exercise interrupt acknowledgement,
  ordering across counter wrap, priorities, wake latency, task cleanup and snapshots with pending
  waits.

**Exit check** Literal native fixtures verify block operations and device responses at exact
edges. Two guest tasks retain their own refusal state. Guest timing fixtures show repeatable
alarm, frame and sound events.

## Parallel work · Deliver the two guest libraries

- Build `LIBGFX.O` with C and HolyC32 headers. Implement ownership, raster setup, drawing and
  clipping, scratch allocation, byte uploads, text, buffered presentation and dirty regions.
  Add the thin tile, affine sprite and Copper helpers. Migrate the existing demos where the
  library covers their operations and add the 1024 × 768 HolyC32 example.
- Build `LIBSND.O` with the same link and error conventions. Implement ownership, sample RAM,
  note rates, channel and voice allocation, synth and filter controls, deterministic MOD timing
  and concurrent effects. Reuse one MOD engine across the library and player. Migrate the
  existing demos and verify a HolyC32 sample that plays an effect over music.
- Use shared device access conventions and verify that busy or locked operations can be retried
  without killing the caller. Measure drawing cost in guest edges, compare desktop and monitor
  frames, and measure sound samples and tempo on the guest timeline.

**Exit check** Both guest libraries link from the host and on CONS-32, including the declared
ABI fixtures. The graphics and sound demos satisfy the same independently observed device and
timing contracts.

## Final integration · Bind the libraries to Lisp

- Bind library calls through one signature-driven guest bridge. Validate Lisp integers, fixed
  values, buffers and handles before a call. Surface library errors as Lisp conditions and
  preserve guest processes and library ownership through waits and restarts.
- Run a guest Lisp program that renders and presents bounded updates, plays music with an
  independent effect, and stays responsive while the devices are active. Drive it from MCP and
  verify the framebuffer and sound output. Exercise v5.1 block transfers, flagged device refusals
  and precise waits on this path. Record the exact behavior when the active session is saved or
  restored with transient device resources.
- Verify the routine repository suites. Keep longer release evidence on named opt-in targets
  and run it when the delivery gate requires it.

**Exit check** A single Lisp world uses both shared libraries on CONS-32. Its program keeps
rendering and playing sound while the REPL and GC remain responsive. The GUI phase can use the
verified bridge and device contracts.
