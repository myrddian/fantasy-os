<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 sequencer implementation plan

The [sequencer design](../specs/2026-11-29-sequencer-design.md) passed independent proposal
review at SHA-256 `421ef64d851b3316fd0c91937ef0f3d19b263d0fec6925d7b5aadd2ebbc0a31c`.
The implementation baseline is `eb46875e8b344e37c06ee7ff81eb9b148d667f42`, which adds ADR 0032
to the code at `a8cf7af`. Recheck the code and ADR against the delivery branch before dispatch.

The owner selected one external bus master and one physical transaction latch in the CPU bus
unit. The list engine competes as an internal CPU requester. SQ00 records that correction in
ADR 0032 and freezes the remaining contracts and edge proofs. Implementation starts after SQ00
is independently approved and integrated. The ledger records the implementation dispatches.

## System ownership and programmer APIs

The kernel owns channel allocation, scheduling authority, DMA buffers and revocation. Normal
applications use the existing sound, graphics and file APIs. Their authorized system and
library backends choose sequencer work when it fits the operation and retain the established
software or CPU native block-transfer path when capacity, timing, hardware or an older kernel
requires it, or when measurement shows CPU service is faster. Keep normal
callers independent of command encodings, MMIO, channel IDs and DMA buffer management.

V1 adds no application-facing sequencer API. `Seq*` is an internal driver and library interface.
Expert use is opt-in through the low-level machine and development interface. It uses the same
kernel-controlled admission and cancellation model when used in the guest OS. The default
application SDK exposes existing high-level calls and no raw channels, encodings or MMIO.

Exercise acceleration from ordinary audio playback and synth schedule calls, `gfx_present`
or its existing presentation path, `FileRead` and `Print`. Preserve their existing synchronous
return and effect semantics. The filesystem owns disk selection, transfer buffers and completion.
The console owns row lifetime through repaint, switch and handoff. Keep existing callers and
Lisp modules portable. SQX independently reviews the extensions to the approved SQ00 contract.
Keep backend selection deterministic and use SQ17 measurements to set any size cutoffs.

## V1 delivery graph

An arrow means the source deliverable must be approved and integrated before its successor can
start. Each node's table row gives its direct prerequisites, and its section defines the artifact
and acceptance evidence.

```mermaid
flowchart TD
    SQD["SQD Reviewed architecture design"] --> SQ00["SQ00 Contract and edge proof"]
    SQ00 --> SQ01["SQ01 Shared machine edge"]
    SQ00 --> SQ02["SQ02 Command engine and control"]
    SQ00 --> SQX["SQX System-only disk, console and visibility contract"]
    SQ01 --> SQ03["SQ03 Single-latch arbitration"]
    SQ02 --> SQ03
    SQ03 --> SQ04["SQ04 PCM ingress"]
    SQ04 --> SQ05["SQ05 Timed actions and tracker"]
    SQ05 --> SQ06["SQ06 Graphics publication and handoff"]
    SQ03 --> SQ07["SQ07 Kernel API and lifetime"]
    SQX --> SQ07
    SQ06 --> SQ08["SQ08 Snapshot and host ABI"]
    SQ14 --> SQ08
    SQ16 --> SQ08
    SQ05 --> SQ09["SQ09 LIBSND"]
    SQ07 --> SQ09
    SQ06 --> SQ10["SQ10 LIBGFX"]
    SQ07 --> SQ10
    SQ09 --> SQ11["SQ11 Lisp and system image"]
    SQ10 --> SQ11
    SQ06 --> SQ12["SQ12 FPGA vectors and port budget"]
    SQ14 --> SQ12
    SQ16 --> SQ12
    SQX --> SQ14["SQ14 Kernel-owned sector-to-RAM service"]
    SQ03 --> SQ14
    SQ14 --> SQ15["SQ15 FileRead integration"]
    SQ07 --> SQ15
    SQX --> SQ16["SQ16 Kernel-owned console row service"]
    SQ06 --> SQ16
    SQ07 --> SQ16
    SQ08 --> SQ13["SQ13 Integrated qualification"]
    SQ11 --> SQ13
    SQ12 --> SQ13
    SQ15 --> SQ13
    SQ08 --> SQ17["SQ17 Backend experiments and policy"]
    SQ11 --> SQ17
    SQ15 --> SQ17
    SQ17 --> SQ13
```

## Delivery ledger

| Node | Direct prerequisites | Implementer agent role | Reviewer agent role | State |
| --- | --- | --- | --- | --- |
| SQD | None | `design_implementer` | `design_reviewer` | Finished |
| SQ00 | SQD and owner decisions in the design | `seq_contract_implementer` | `seq_contract_reviewer` | Finished |
| SQ01 | SQ00 | `seq_edge_implementer` | `seq_edge_reviewer` | Finished |
| SQ02 | SQ00 | `seq_command_implementer` | `seq_command_reviewer` | Finished |
| SQX | SQ00 | `seq_system_contract_implementer` | `seq_system_contract_reviewer` | Finished |
| SQ03 | SQ01, SQ02 | `seq_bus_implementer` | `seq_bus_reviewer` | Finished |
| SQ04 | SQ03 | `seq_pcm_implementer` | `seq_pcm_reviewer` | Finished |
| SQ05 | SQ04 | `seq_timing_implementer` | `seq_timing_reviewer` | Finished |
| SQ06 | SQ05 | `seq_video_implementer` | `seq_video_reviewer` | Finished |
| SQ07 | SQ03, SQX | `seq_kernel_implementer` | `seq_kernel_reviewer` | Finished |
| SQ08 | SQ06, SQ14, SQ16 | `seq_snapshot_implementer` | `seq_snapshot_reviewer` | Finished |
| SQ09 | SQ05, SQ07 | `seq_libsnd_implementer` | `seq_libsnd_reviewer` | Finished |
| SQ10 | SQ06, SQ07 | `seq_libgfx_implementer` | `seq_libgfx_reviewer` | Finished |
| SQ11 | SQ09, SQ10 | `seq_lisp_implementer` | `seq_lisp_reviewer` | Finished |
| SQ12 | SQ06, SQ14, SQ16 | `seq_fpga_implementer` | `seq_fpga_reviewer` | Finished |
| SQ13 | SQ08, SQ11, SQ12, SQ15, SQ17 | `seq_integration_implementer` | `seq_integration_reviewer` | Finished |
| SQ14 | SQX, SQ03 | `seq_disk_engine_implementer` | `seq_disk_engine_reviewer` | Finished |
| SQ15 | SQ14, SQ07 | `seq_disk_kernel_implementer` | `seq_disk_kernel_reviewer` | Finished |
| SQ16 | SQX, SQ06, SQ07 | `seq_console_implementer` | `seq_console_reviewer` | Finished |
| SQ17 | SQ08, SQ11, SQ15 | `seq_bench_implementer` | `seq_bench_reviewer` | Finished |

### Coordination and review

The coordinator owns the ledger, selects ready work, reserves overlapping paths and records each
dispatch. Spawn a distinct implementer and reviewer for the node, with separate work contexts.
The reviewer reads the approved inputs and examines the immutable candidate independently.
The implementer handles fixes. The coordinator manages integration and has no substitute approval
for the assigned reviewer.

Record each node's base commit, both actual agent IDs, candidate commit or file-manifest digest,
tests and results, reviewer verdict, integration revision and any blocker. Use the sequence
**Ready → In progress → In review → Approved → Finished**. A reviewer verdict of **Changes
requested** returns the node to its implementer. Approval attaches to the exact candidate.
A changed candidate or a behavior-changing integration fix returns to independent review.
For an unchanged join, record the matching manifest and integration checks. The coordinator
marks **Finished** only after approval and integration, then updates successors. When a
prerequisite changes its published interface, return dependent candidates to review.

Use separate worktrees or non-overlapping path assignments. SQ01 owns machine-edge plumbing,
SQ02–SQ06 own their phase-specific implementation, SQ07 owns the guest header and shims, and
SQ08 owns the coordinated format and ABI version switch. Keep any new internal seam
testable with its predecessor revisions. Until SQ08 publishes v19/v16 together, enable the
sequencer only in component fixtures and explicitly opted-in full-machine test fixtures.
Reject a v15 save from any such fixture with non-reset sequencer CPU, IRQ, PCM or graphics
state. Exercise that rejection before every integration of a fixture that can activate the
sequencer. Intermediate revisions stay on the integration branch, outside release artifacts.
SQ09 and SQ10 each own their library export list in `Makefile`. Coordinate its other sections,
shared headers, test registration and specification edits before parallel dispatch. Rebase
against the reviewed prerequisite revisions before asking for review.

On each code candidate run its focused checks, then the repository's `make test` before
committing and `make test-desktop` when desktop code changes. SQ13 runs `make test-all` once for
the merge candidate under [AGENTS.md](../../../AGENTS.md). Run `make test-selfhost` only on
request. Keep timing assertions deterministic and run host performance measurements separately.

### SQD · Reviewed architecture design

The architecture deliverable is the [sequencer design](../specs/2026-11-29-sequencer-design.md)
at the approved digest above. `design_reviewer` independently reviewed `design_implementer`'s
revision and approved it as the proposal used by this plan. SQ00 owns acceptance of the
remaining architectural decisions and the formal specification.

### SQ00 · Contract and edge proof

**Dispatch.** The owner authorized settling the remaining v1 contracts and delivering the
feature. `seq_contract_implementer` and `seq_contract_reviewer` are working from the baseline
above. Runtime implementation starts after the reviewer approves the exact contract revision.
The first candidate required changes to terminal-edge ordering, release of unpublished staging,
and the mixed-sample guarantee in the presence of a competing direct register write.
The independent reviewer approved the corrected six-file contract manifest at SHA-256
`7fdd47970e1d9ec7b7eb6b3f164ffed9b6004372d28501ff26a917e36dcceb80`.
The coordinator verified those bytes in the delivery worktree. The recorded worst cases
are timed MMIO ready at R+3 and critical PCM RAM ready at R+6. Baseline `make check test-core`
passed before runtime implementation.

**Deliverable.** Record the owner's rulings and update ADR 0032 for internal CPU bus ownership.
Preserve the ADR 0017 sole-external-master contract. Freeze the bus v8, peripherals v12, C/Odin
ABI 19, snapshot v16 and appended kernel ABI contracts. Assign the final control page, IRQ,
opcodes, descriptor and capability layouts, allowed ranges and priority rules before code forks.
Record decisions for lock replies, deadline admission and tracker capacity, graphics staging and
row timing, and RAM sink and SRAM COPY scope. List version activation and rejection behavior.

**Acceptance.** Review independently derived edge tables for normal, urgent, critical and timed
service, burst rounds and retries, sample phase, alignment with CPU ROM and long graphics locks,
and the before/after vertical-blank boundary. Define the first eligible edge for each bound,
check the proposed 12-edge service and 16-edge reservation against worst alignments, and resolve
contradictions before advertising them. State whether startup is best effort until STREAM binds,
what software observes while it waits, and the guarantee once primed. Record phase and storage
ownership so later nodes can independently derive expected values.

### SQX · System-only disk, console and visibility contract

**Approval.** The independent reviewer approved the [system services contract](../../../spec/devices/mmio-v12-system.md)
at SHA-256 `2a464fc59049e10c7165ca42d085f513ef4dc14909ab4aa6accf81f0e9e60557`.
The coordinator verified it and the unchanged SQ00 manifest in the delivery worktree.
The extension defines system-only descriptors and canonical terminal state. Its normal grants
preserve the SQ00 deadline proof.

**Deliverable.** Extend the approved SQ00 contract for kernel-owned sector-to-RAM and console
row copies, private sequencer interfaces, and stable channel visibility in debugger and MCP.
Specify disk/FAT serialization, source LBA authority, full-sector safe DMA ranges, completion
and reset/close, short or unaligned fallback, and the lists or internal commands used by disk.
Specify text/glyph destinations and the console generation/lifetime through repaint, scroll and
switch. Bound service and CPU fallback with these clients active so they preserve proven audio
service. Fix exact snapshot and debug ABI additions. Keep ordinary application APIs synchronous.

**Acceptance.** Independently verify disk and console grants stay internal to their drivers,
and verify no new wait introduces an ownership cycle or timing regression in SQ00 audio bounds.
Review same-edge effects and file/console compatibility. Record the agreed common list
conventions and explicitly identify existing engine differences.

### SQ01 · Shared machine edge

**Approval.** The exact five-file manifest `b2990e648e6386e1128f7efccd2f867e611b8aa036331ad7311cf5c18d97b2ff`
was independently approved and matched the delivery worktree. The isolated baseline overlay
passed `make check test-core test-memory test-native test-device-profile`, including 220 machine
tests. The fixed device and terminal-edge traces were independently inspected.

**Deliverable.** Factor one canonical C machine edge in `hardware/memory/machine_run.c` and
the CPU/device clock paths. Route Odin scalar, profile and trace execution through it from
`simulator/machine/clock.odin`. Keep isolated CPU and device-only API behavior and align
actual legacy ERROR and profiled REFUSED behavior across scalar and batch entry points.
Provide the seam for requester/response attribution, parked WAITIRQ events and quiet-window
eligibility. Preserve old monitor trace fields.

**Acceptance.** Compare baseline CPU, RAM, devices, IRQ samples and retired counts across
one-edge, traced, profiled, breakpoint and batch runs, including legacy and native profiles.
Check varied budgets, same-edge bus commit and device tick, trap and WAITIRQ wake. A terminal
transition honors any already committed response and ordinary tick. Subsequent zero-edge
HALT/fault run and step calls leave the external bus, RAM, device state, event counters and
virtual time unchanged. Run `make test-core test-memory test-native test-device-profile` and
the machine clock/WAITIRQ differential fixtures.

### SQ02 · Command engine and control

**Approval.** The revised 14-file manifest `4f242bd42d59c5400057e7f2ba658574ff7e9a1c8d11dcb87428543014a1ed1f`
was independently approved and matched the delivery worktree after `make check test-core
test-devices` passed in isolation. The revision distinguishes pre-arm state from newly true
same-edge events and tests the exact SIGNAL and late-arm boundaries.

**Deliverable.** Add the four list channels under `hardware/cpu/`, separate from the existing
microword sequencer. Implement bounded decode, full-word MOVE/COPY, WAIT/STREAM handoff states,
control flow, SIGNAL and END with explicit start/stop/status and generations. Wire the
sequencer control page and central IRQ source through `hardware/devices/{bus,irq,devices}.c`.
Provide endpoint hooks and a component request/response harness for SQ03–SQ06.

**Acceptance.** Check independent command encodings, partial fetches, range limits, overflow,
reserved bits, alignment, direction and permission, overlap and undefined target rejection.
Inject endpoint error/refusal and confirm terminal channel status and COPY progress without
changes to CPU fault/refusal state or unrelated devices. Exercise cancellation before and after
a committed word, generation reuse, same-edge event/ACK and the ordered local and central ACKs.
Confirm disk, raw IRQ and ungranted RAM stay out of ordinary list admission. SQ14 owns the
separate kernel-only disk dispatch. Run the component and
device fixtures in `make test-core test-devices`.

### SQ03 · Single-latch arbitration

**Approval.** The revised bus worktree matched the independently approved 24-file manifest
`fd41b4edc881335ca7badce5f7cd0264a67cb773ab72f3ef9849aa136eac85b3`.
`make check test-core test-memory test-native test-copper-blitter` passed, including 220 machine
tests and the 16/32 MiB Copper and Blitter pixel and replay cases.

**Deliverable.** Integrate the list requester in `hardware/cpu/{bus_unit,units,fetch,stack}.c`
and the CPU edge path. Admit CPU own/return-stack and fill/spill, native prefetch and list
traffic through the existing physical request latch. Route ready/wait/error to the recorded
purpose and channel. Implement the certified graphics lock response via the existing bus
path and the logical CPU retry state. Keep unrelated READY-low holds in their existing
protocol. Deliver RAM sink snooping before enabling that target if SQ00 includes it. Extend
quiet-edge invalidation for active requests and parked-CPU progress.

**Acceptance.** Independently trace one external latch, no external bus grant or second
memory port, normal/urgent/critical priorities and sustained fairness at every phase.
Verify saturated CPU and prefetch, recursive stack write-back, unmatched refusal, and every
certified lock/retry phase including same-edge release. Check branch and WAITIRQ flush while
CPU prefetch is logically parked, with a live sequencer latch: only prefetch is discarded.
Check exactly-once bus commits on HALT/fault and the CPU-side reset and load cleanup used
by SQ08. Exercise scalar/batch equivalence across arbitrary budgets. A debugger
microstep ends at CPU retirement, terminal state or its explicit budget under refill, including
the existing 256-edge cap. Verify RAM-sink cache/stack coherence and no code or kernel writes for
the chosen target scope. Run `make test-core test-memory test-native test-copper-blitter`.

### SQ04 · PCM ingress

**Approval.** The independently approved 17-file manifest
`cecbf91ced6b01314e56dd0af13490c005f47d238a35e203d35d21a248e97930` matched the worktree.
`make check test-core test-devices test-sound` passed in isolation. The real-lock fixture
observed the worst critical PCM refill at R+6 with a timed contender.

**Deliverable.** Add the 256-word stereo ingress FIFO to `hardware/devices/sound_output.c`
and its sound state. Bind the CPU sequencer ring to it with committed tail, monotonic pointers,
thresholds, refill admission, separate startup states and finite clip drain. Preserve
the existing host PCM output ring and legacy mixer when inactive.

**Acceptance.** Start from a real list acceptance with no populated FIFO. Exercise zero-empty-edge
saturation before STREAM binding and observable timeout/cancel, then bind and prove priming
and refill under the admitted guarantee. Compare signed stereo samples, mix gain/clamp,
362/363-edge cadence and guest underrun status separately from host output loss. Check tail
rewind or overflow rejection, ring and counter wrap, same-edge enqueue/consume and IRQ,
half-full rearm, empty-to-ready, a short clip, and cancellation. Use independent traces for
maximum ROM and continuous certified graphics-lock contention, both with timed contention
stimulated at the grant interface. Run `make test-devices test-sound`.

### SQ05 · Timed actions and tracker

**Approval.** The independently approved 10-file manifest
`fe462c76fec6c37461f160bd8f8ba9862c7fcf14af78c8e21b1255a2c5fdbaad` matched the worktree.
`make check test-core test-devices test-kernel-timing` passed. Fixtures fetched timed lists,
observed R+3 under ROM contention, mixed the expected sample at edge 726, and retained R+6 PCM
service under a real Blitter lock and a timed contender.

**Deliverable.** Implement prepared WAIT/SIGNAL, bounded timed MOVE and the approved
exact-sample tracker admission in the CPU list engine and device sample-event phase. Use the
actual CPU, sound, vblank, Blitter and FIFO clocks. Admit raster-row WAIT only if SQ00 freezes
its timing model. Reject overlapping, stale, late and unsupported reservations with a defined
status. Retain best-effort behavior for unreserved list work.

**Acceptance.** Compare exact event, IRQ sample and mixed-sample edges from independent
fixtures across wrap, competing streams, saturated CPU and graphics lock/retry. Check event
edge E and adjacent edges for SIGNAL and MOVE, and confirm a prepared tracker write affects
the selected sample even when its register becomes observable earlier. Check admitted capacity,
same-sample conflicts, malformed actions, late misses with no late write, CANCEL, and
no virtual-time drift while the debugger is stopped. Rerun SQ04 with real timed traffic.
Run `make test-devices test-kernel-timing` alongside the new edge fixtures.

### SQ06 · Graphics publication and handoff

**Approval.** The independently approved 26-file manifest
`94ba84cf31787a7dae7a03961bc0e3899bc427cd1773619122843a74fbbe5756` matched the worktree.
Component, core, device, graphics, Copper/Blitter and virtual console suites passed. A queue
failure withdraws an unpresented DMA write and suppresses its same-edge staged publication.

**Deliverable.** Implement approved target apertures and the finite display staging bank in
`hardware/devices/video_frame.c` and the associated region, glyph, Copper and Blitter paths.
Validate and arm completed work before the target blank. Preserve latch, render, page flip
and Blitter queue start order. Model live glyph/raster storage, affected CPU register
conflicts, protected scratch and descriptor ownership, including the Blitter's 48-edge fetch
and BUSY status on a READY queue kick.

**Acceptance.** Compare complete old/new frames and state for E−1, E and E+1 around
publication, including missed deadline, concurrent raw writes, cancel and reset. Check
inactive Copper banks, scene SUBMIT and renderer Busy, sealed pages and graphics locks, and
hidden/live glyph rules. Check scratch half-word visibility, running queue release and late
start rejection. Exercise console or GUI ownership hooks available on the base. If GUI G1
lands, recheck lending, scene lease, console switching and release in the integration join.
Run `make test-devices test-graphics test-copper-blitter test-vcon`.

### SQ07 · Kernel API and lifetime

**Approval.** The independently approved 12-file manifest
`b0c0ad4340ee44b8f48cfbf1131df293ab0dd4b33feb11cfd25e1330bdb8ecdb` matched the worktree.
The five focused legacy checks and an enabled guest fixture passed. The fixture exercised
foreign and stale handles, IRQ wake and timeout, task kill and page reclamation.

**Deliverable.** Add the approved open, close, query, wait and ring-publication ABI with
append-only shims in `kernel/exports.c` and `kernel/profile_exports.h` as applicable. Update
the private kernel and system-library headers for those internal shims. Keep sequencer declarations
out of the default application SDK. Own admission, copied lists, buffer pinning, generation
handles and sleep/IRQ rechecks in the kernel. Integrate the scheduler,
sound/graphics claims, task exit/kill/trap and module unload before heap, pair and device
release. Protect page holdings across owner handover or use approved brokered buffers.
Test the generic kernel path with a command/IRQ fixture while graphics and sound hardware
continue in parallel. Keep a shared admission and revocation path for system clients and
expert callers. Media handoff end-to-end belongs to SQ13.

**Acceptance.** Exercise simultaneous waiters, ACK races, timeouts, stale handles, IRQ source
order, current task versus caller-program ownership, page free during flight, owner revoke,
generation and task slot reuse, and deferred file-call cleanup. Verify failed opens roll back
pins and reservations, old shim addresses stay fixed and legacy capability detection is safe.
Run `make test-kernel test-kernel-checkpoint test-kernel-profile test-kernel-timing test-device-abi`.

### SQ08 · Snapshot and host ABI

**Review.** The first candidate passed focused checks and real v15 migration and replay.
The reviewer found a malformed snapshot could restore a timed admission cooldown beyond the
maximum live deadline horizon. The revision adds a full-width bound and atomic rejection test.
The independently approved 64-file manifest
`35d038a493bc9297c7f00278d8ad70af35939a07824d58704eb922784ac6170a` matched the worktree.
Core and device suites, debugger, MCP and local SDL attach passed on the exact revision.
Direct and save/restore-split replay from the real v15 fixture produced byte-identical v16 files.

**Deliverable.** Publish matching v19 C headers/Odin bindings and v16 machine snapshots.
Update `hardware/cpu/snapshot*.c`, device payload validation, `simulator/bindings/cpu.odin`,
and `simulator/machine/snapshot*.odin`. Serialize the physical owner, parked CPU, channel
state and arbitration in the CPU block. Serialize PCM, graphics staging and pending IRQ in the
device payload. Validate cross-record ranges, destination and phase state before replacing the
machine. Include the joint reset/program-load hook and ROM idle checks. Wire owner/channel
observations through existing monitor, debug and MCP surfaces. Show PC, command, wait kind,
target and blocked reason for each channel, with identical passive headless and desktop
attach output. Protect host RAM-edit overlaps and document watchpoint attribution.

**Acceptance.** Round-trip snapshots at partial command/descriptor fetch, COPY halves,
certified lock/retry, IRQ, priming/active PCM, pending display publication and frozen terminal
state. Resume validation and compare CPU, RAM, published pixels and PCM at exact edges.
Load v12–v15 fixtures, including a real v15 prior-build image. Reject invalid versions, sizes,
owner/channel mismatches and corrupt latched state without changing the live machine.
Verify the transitional v15 active-state save rejection and switch public activation and
save together to the matched ABI v19 and format v16.
Verify passive peek, protected debugger edit, interactive/headless, live attach and unchanged
legacy trace consumers. Run `make test-core test-debugview test-debugui test-mcp test-attach`
and the machine snapshot and batch differential tests.

### SQ09 · LIBSND

**Approval.** The independently approved 17-file manifest
`c25e78b76a246a3ed7dbc1b1d28ef216562d879fc758e77504ab379664cd638c` matched the worktree.
Legacy LIBSND, sound software and device ABI passed. An enabled guest verified normal
scheduled synth writes, CPU fallback and voice-steal cancellation. The experimental resident
PCM path matched the nonzero waveform and remains disabled in packaged builds pending SQ17.

**Deliverable.** Add an internal PCM stream backend and tracker-list builder in
`system/libsnd/`. Select the sequencer backend for
existing sound schedules when their semantics fit its sample and capacity limits. The library
owns list construction, buffer publication and teardown through the existing sound claim and
kernel admission interface. Update the `LIBSND_EXPORTS` list in `Makefile` and the
[LIBSND ABI](../../../spec/abi/libsnd-v1.md) or its approved successor. Preserve legacy MOD
and software scheduler fallback for unsupported or overloaded patterns.

**Acceptance.** Exercise compiled C and HolyC32 callers via the library, including supported
tracker timing, stream data production, underrun and refill status, partial startup timeout,
drain and close, session replacement and owned-buffer release. Check operation against an older
kernel/profile and existing MOD demos. Run `make test-libsnd test-sound-software test-device-abi`.
Prove at least one existing scheduled sound call uses the system backend without a custom list
from the caller, and that an ineligible schedule preserves its software timing and status.

### SQ10 · LIBGFX

**Review.** The first candidate passed the enabled and legacy guest checks. The reviewer
requested an authoritative admission observation after the queue kick and an interrupt-safe
post-STOP generation check before falling back to a CPU kick.
The corrected ten-file manifest `d21e53fb2dd7d285b874bb34731ee4a041658a68890b12dbc628ffc0f540a149`
passed independent review and exact legacy/active tests. Injected torn status fails the first
revision and passes the correction. The enabled HolyC32 monitor and desktop pixels match.

**Deliverable.** Implement sequencer-backed guarded queue submission inside the normal LIBGFX
session. Keep the existing single-register `gfx_present` flip and fence path and exercise
atomic staged publication from a developer fixture. Keep list builders internal and expose
high-level status only where existing calls need it. Use existing graphics session, Copper/Blitter queue,
raw/hidden window and presentation conventions and ownership-aware teardown. Update
`LIBGFX_NAMES` in `Makefile` and the [LIBGFX ABI](../../../spec/abi/libgfx-v1.md) or its approved
successor. Preserve existing fallback paths for older hardware/profile and unsupported targets.

**Acceptance.** Exercise C and HolyC32 callers on the intended frame, with prepared bank
switch, missed deadline, retry, conflict, cancellation and queue handoff. Verify session close
and owner release both prevent stale publication. Verify no unauthorized scene/raster targets
on the available GUI/lease integration. Run `make test-libgfx test-libgfx-video test-device-abi`.
Prove ordinary caller paths pass no raw commands and that backpressure takes the existing path
without publishing half a staged update or duplicating the caller's effects.

### SQ11 · Lisp and system image

**Approval.** The independently approved five-file manifest
`be36599c90c6c3571d95521abd85fa71994978ef22c15822a85d29b1534b67cc` matched the worktree.
Seed and guest-native fixtures verified scheduled synth, graphics fence, stereo, non-local
cleanup, legacy fallback and save/restore through the existing library and package paths.

**Deliverable.** Extend `system/lisp/device/` signatures, invocation, statuses, resources and
lifecycle with typed process-owned handles, bounded marshalling and cleanup on unwind.
Expose wrappers in `system/lisp/media/{SND,GFX}.LSP`. Package the updated libraries and a
guest example in the system image through the existing `Makefile` paths. Keep portable Lisp
bands free of active sequencer handles.

**Acceptance.** Exercise interpreted and native cached entry points, stale and cross-process
handles, failed marshalling, normal close and non-local exit, shutdown with pending work and
band-save refusal until resource cleanup. Cold and warm boots and existing Lisp media demos
keep working. Run `make test-lisp-media test-lisp-media-native test-lisp-devices test-lisp-device-band`
and the new combined audio/display guest example.

### SQ12 · FPGA vectors and port budget

**Approval.** The independently approved three-file manifest
`84f8b4c01a7a25c722a519ddf570a1d999f066b6b0ed85bfc24cf82d676c06c5` matched the worktree.
The reviewer ran the held C component binary and reproduced 19 arbiter vectors and 1,609
disk, text and glyph bus steps. Physical board service remains unmeasured.

**Deliverable.** Update [FPGA verification](../../fpga-and-verification.md) with the CPU's sole
external master, certified retry handshake and private endpoint paths. Budget the 1 KiB PCM
FIFO, display staging and selectors, and candidate SDRAM/BRAM ports under scanout, Blitter
scratch half-word reads, existing audio fetches and RAM DMA. Publish reproducible edge vectors
for a later RTL implementation.

**Acceptance.** An independent reviewer reproduces the port and service arithmetic and exercises
the C vectors for grant/response, locks, audio consumption and display publication. Record the
measured or unresolved board memory assumptions for future RTL qualification. V1 delivers the
reference-machine contract and vectors. Board timing remains a later verification result.

### SQ13 · Integrated qualification

**Approval.** The independent reviewer approved the exact integrated candidate, based on
`a8cf7afd487f6f5f1ab663c3808f38557090689b` with 211 paths in the manifest
`86ff612d6bfdf6e70c9e891af9118aa0ad41dda3411786b2571961a617903f29`.
`make -j4 test-all` passed in 3m 48s with matching before and after manifests. The full test log
SHA-256 is `8b4aa56093de7cf3aa77f6e1dfff2f292f2736b5ad88015c6c336bbcae6137fc`.
It covered 223 machine tests, guest IRQ and alarm timing, FAT, debug and MCP, SDL attach,
LIBSND, LIBGFX, Lisp, MOD playback and Robo-Soccer. The reviewer also reran migration from a
real v15 snapshot and verified byte-identical v16 replay through a split save and restore.
Qualification updated the v16 wire-size check and two startup observation windows. The
functional assertions and SQ17 benchmark inputs carried forward intact.

**Deliverable.** Join the approved revisions and confirm the normal boot, monitor, MCP, SDL
and guest library entry points. Run an end-to-end guest workload with simultaneous streaming PCM
and display publication while the CPU runs. Exercise Blitter handoff, task kill, WAITIRQ wake,
reset/reload, snapshot restore and resumed operation. Check unchanged FAT v3 disk behavior
and existing GUI, Lisp, MOD and Robo-Soccer paths.

**Acceptance.** Record independently checked edge bounds, underrun and display correctness,
the join revision, and one `make test-all` result before offering the branch for merge.
Verify SQ17 measured the source and backend policy used by the release. Rerun affected cases
if integration changes that policy or the timing of the measured paths.

### SQ17 · Backend experiments and policy

**Approval.** The [benchmark report and device map](../../research/sequencer-bench.md)
and companion raw data passed independent review and integrated at the exact 26-file manifest
`d450623d7587ec34e532bc6eb3ced8076133fd9b3330a5e687c0bd4d1f6f06f0`.
Review matched the FileRead, mixed audio and MOD rerun data byte-for-byte, repeated the
scalar PCM and display proof, and checked the exact disk trap and FAT checkpoint pass.
The packaged duel reaches its first scene six vblanks after baseline and matches the baseline
publication counts at each of the first 120 vblanks after that first scene.
The measured resident audio and synchronous graphics queue paths retain their faster existing
backends. The ordinary mixed trial proves active PCM during `Print` and `FileRead`. The
developer fixture proves prepared PCM and full-bank publication together. Throughput checks
ran on an M5 Max. The ADR 0025 reference host result remains open.

**Deliverable.** Add reproducible before/after benchmarks and an evidence-backed device map
that guide the system's backend choices. Use both existing programs through ordinary APIs and
targeted custom lists through the developer fixture. For each usable target family, record which
data directions, widths, alignment, batch sizes, waits, and ownership modes work. Record the
measured best path and any dependencies such as a prefilled PCM stream, hidden draw page, inactive
Copper bank, Blitter scratch claim or prepared publication. Include deliberately unsupported
cases and check their defined refusal behavior. Keep custom lists and profiling out of normal
application APIs. Use measured crossover points to tune deterministic backend selection.

**Acceptance.**

Run a pre/post benchmark using separately built executables from the pinned v15 baseline
and the qualified feature revision. Use a matched guest workload with concurrent PCM and
scheduled display publication. Run its legacy CPU-serviced path on the baseline, its legacy
path on the new build with the sequencer idle, and its normal application API path on the new
build with confirmed sequencer-backed stream and display work. Keep PCM payload, display
output, deadlines, CPU background
work, warmup and measurement window fixed. Compare mix output, published frames and misses
before attributing timing changes. Report useful CPU work per frame, guest bus displacement
and service, and host throughput and frame-time p99 with the sample count and host details.
Retain the reproducible commands, revisions and raw results. Also cover the duel, panel,
tight ALU/prefetch, MOVEW/MOVER and maximum graphics-lock contention. Extend the existing
`bench-bus-idle`, `bench-blocks` and emulator performance paths to capture grant types,
displacement, jitter, FIFO minimum, guest underruns and throughput. Run performance workloads
alone with host/toolchain details, p99 and guest MHz. Evaluate the 16 MHz desktop objective
on the [reference host](../../adr/0025-emulator-realtime.md), which is distinct from deterministic
service assertions. The baseline idle-slot study is an upper bound and cannot establish
active-list capacity. Record any necessary acceleration follow-up before qualifying the release.

Demonstrate lower CPU work for both ordinary audio playback and ordinary `FileRead`. Benchmark
aligned, full-sector file reads across clusters with real media and matched bytes, and include
the software fallback for small or unaligned reads. Report CPU time or issue/retire counts
alongside elapsed I/O latency. Exercise actual `Print` repaint under concurrent audio and read.
Measure eligible transfers using legacy CPU loops, CPU native block operations such as MOVEW
and MOVER where legal, and actual sequencer service. Sweep sizes around small writes, a text row,
one sector and larger blocks. Account for setup, validation and wake overhead. Record both
synchronous completion latency and CPU work available to other tasks. Repeat with and without
contention. Profile existing workloads such as MOD playback, file tools, console scrolling,
Robo-Soccer and the 1024×768 panel, with the normal APIs choosing each backend. Qualify default
selection with those results. If latency and CPU savings disagree, record the workload and
retain the faster synchronous path unless the validated CPU budget benefit justifies the switch.
Use custom-list cases to characterize command fetch overhead, the cost of reusing or queueing
prepared work, per-reply stalls, batch throughput and the best observed gain with real output
validation. Report reproducible workloads whose results materially exceed a default backend's
performance and explain what would let the normal API capture those gains.


### SQ14 · Kernel-owned sector-to-RAM service

**Approval.** The integrated 18-file manifest
`be203c8945b2555691a464e56d3e37b131583cc8e922e4d658ee5b1f3c2d5561` independently passed review
and `make check test-core test-devices test-disk`. Tests cover the 32-edge read and 640-edge
uncontended copy, unchanged medium bytes, actual PCM priority and no late write after reset.

**Deliverable.** Implement the reviewed system-only read and sector copy interface. Use the
existing medium, one sector buffer and bus controller. Preserve LBA geometry, disk busy and
completion timing, byte lanes, disk image format and the existing write path. Add the agreed
buffer and LBA validation, exact completion/cancellation, snapshots and tests. Cover both
qualified main-bus retry and saturated CPU interference with audio running.

**Acceptance.** Compare same image sectors and read-only image exports, range failures, short
or unsupported shapes, CPU and sequencer disk conflicts, and task close or reset between words
and sectors. Validate directory and FAT operations and show no stale destination writes after
buffer release. Test legacy disk I/O with the feature idle. Run `make test-devices test-disk`.

### SQ15 · FileRead integration

**Approval.** The independently approved 14-file manifest
`bdf40da5187d2432b7584ad2309a1e536d8de0f8ec73ed7936c6c4131a75f1a6` matched the worktree.
Legacy kernel and file-tool suites passed. An enabled guest verified ordinary FileRead
eligibility, file length, fallback, a real pinned waiting reader and deferred kill.

**Deliverable.** Select the sequencer path from ordinary `FileRead` and `FileReadAt` for
eligible full sectors. Keep the filesystem lock and existing chain/range semantics. The
kernel owns and releases all disk buffers, waiters and channel state. Retain software handling
for paths and tails that cannot benefit. Application buffers need no additional API.

**Acceptance.** Compare aligned and unaligned destinations, reads at offsets, short reads,
maximum `max` and return-size behavior, FAT chain boundaries, `DiskRead`, error/status handling,
concurrent readers/writers, and deferred task kill. Measure CPU work using the normal file API
in SQ13. Run `make test-kernel test-tools test-tools-fsck`.

### SQ16 · Kernel-owned console row service

**Approval.** The independently approved 22-file manifest
`c5b419b386b778e3b19d69c5e67204659c539e9651996379f24e9cb8448f35af` matched the worktree.
An enabled guest verified 40 completed text-row writes through ordinary Print. The hardware
glyph and contention cases passed. The coordinator also checked a supplemental Panic run
that stopped an active row before writing the panic text.

**Deliverable.** Use system-owned row descriptors within the ordinary `Print` and virtual
console repaint path. Implement eligible visible text rows and graphics-console glyph rows
under the reviewed ownership and visibility rules. The kernel owns source staging, generation,
write order, cancellation and software fallback. Preserve smaller character writes, raw
console observation, console switches and cursor semantics.

**Acceptance.** Compare text and glyph bytes, frame output, repaints, scrolls and console
switches. A stale row request cannot write after console ownership changes. Calls keep their
existing synchronous behavior and data visibility. Exercise fallback under busy channels and
actual repaint while PCM and disk reads are active. Run `make test-console test-vcon test-graphics`.

## Shared list conventions

Use common terms for memory-resident work, ownership, wait conditions, list position, terminal
status, errors, cancellation and completion. Document the existing Copper and Blitter formats,
which engines publish a completion IRQ, and the differences in wait and pointer semantics.
Keep existing encodings compatible. Use the same conventions for inspection and authoring tools
where output can be made consistent. Track a unified encoding and tooling as a later design
once each engine's timing, storage and compatibility constraints are measured.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
