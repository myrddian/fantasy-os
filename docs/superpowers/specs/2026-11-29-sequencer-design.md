<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 sequencer design

**Status** · Proposed. Based on the hardware and guest tree at `a8cf7af` and
[ADR 0032 as merged at `eb46875`](https://github.com/myrddian/fantasy-os/blob/eb46875e8b344e37c06ee7ff81eb9b148d667f42/docs/adr/0032-sequencer.md).
The merge adds the ADR alone. This document proposes the bounded behavior and
compatibility decisions needed before the implementation specifications are frozen.

## Scope and evidence

Add a requester inside the CPU bus unit to execute up to four lists. Deliver background commands,
bounded timed register actions, PCM streaming, staged display work, and completion events.
Retain the CPU's MOVEW/MOVER and the graphics-side Blitter/Copper as the bulk and per-row render
paths. Defer disk streaming and new disk command authority to a separate release.

At 16 MHz, a typical 60 Hz frame has about 266,667 edges and stereo PCM consumes 735 words.
The [bus-idle trace](../../research/bus-idle-2026-11-29.md) estimates 4,703–7,436 eligible three-edge
empty slots per frame in the sampled workloads under perfect lookahead. Each COPY word requires
a read and a write. The ALU loop leaves prefetch opportunities and essentially no empty edges.
The data motivates opportunistic service and proves no minimum service rate. Two distinct policies
provide guarantees under saturation below.

## Architecture and data flow

```mermaid
flowchart LR
    C["C / HolyC32 / Lisp builders"] --> K["Kernel owner, handles, buffers"]
    K -->|copied and validated| R["RAM command list and transfer data"]
    K -->|publish tail, start, cancel| Q["Four sequencer channels"]
    U["CPU own, stack, prefetch"] --> A["CPU bus unit and its one physical latch"]
    Q --> A
    A --> R
    R -->|command, COPY source, PCM words| Q
    A --> S["Sound registers, SRAM, PCM FIFO"]
    A --> G["Graphics staging and guarded device targets"]
    Q -->|sticky events| I["IRQ controller"]
    S -->|virtual audio ticks| Q
    G -->|vblank, idle, publication| Q
    I -->|CPU samples next edge| U
    I -->|kernel wait and cleanup| K
    S --> H["Existing host PCM ring, monitor, SDL, MCP"]
    G --> V["Published frame, existing compositor"]
    A --> B["Machine edge runner, trace, snapshots"]
    Q --> B
```

### CPU bus unit and its internal requesters

[CPU v1](../../../spec/microarchitecture/processor-v1.md), [bus memory v7](../../../spec/bus/memory-v7.md)
and [packed fetch](../../../spec/microarchitecture/native-fetch-v6.md) define the current order.
The owner confirmed that sequencer arbitration belongs inside the CPU bus unit. The CPU remains
the sole external bus master under [ADR 0017](../../adr/0017-copper-blitter.md). The existing physical
latch presents both execution and sequencer requests through the same bus wires. The change adds
internal purpose/owner and completion routing, using the existing external wires and memory port.
This proposal uses no lookahead in v1. Correct the second-master language in ADR 0032 when
freezing the specification.

`hardware/cpu/sequencer.c` sequences the CPU's microinstructions. Use distinct source and state
names for the new list engine. Add grants at the normal `units.c`/stack/fetch issue points.
`hardware/memory/` routes only the latched transaction to the existing RAM/ROM or device endpoint
and returns the response to the CPU bus unit. Prevent denied stack write-back requests from
progressing their spill cursor. A busless microword may still retire during a sequencer access.
Denied own, return-stack and fill/spill requests stall and retry. Packed fetch arrival, branch
flush and poison retain their existing semantics. A CPU branch flush may cancel a CPU prefetch
and must leave a sequencer-owned latch intact.

1. At an edge, sample the previous device IRQ level. An already presented access uses that edge
   and completes before CPU execution/device ticking when its endpoint is ready. Its response
   goes to its recorded owner only. A completion only affects the transaction's recorded channel.
2. Preserve the stricter empty-edge criterion for a new normal sequencer grant. When no access
   presented, CPU own/stack and then prefetch win. Spare grants follow fixed channel order,
   subject to the burst rule below. Distinguish an idle edge from an edge on which a transaction
   finishes. CPU replacement issue timing follows existing v7 rules. A normal sequencer grant
   waits for a genuinely empty edge. Admitted guaranteed grants can latch on the first eligible
   free edge following a completion, even if the CPU has a candidate.
3. A release from WAIT gets one urgent grant above prefetch, below CPU own/stack. The scope is
   the prepared adjacent action, with one bounded access. Other work resumes normal priority.
   FIFO occupancy below 128 words gives the refill urgent priority. Ties within the urgent
   class use channel order. Below 64 words, a nonempty committed ring has critical priority
   above the CPU's next issue, including own/stack. An admitted timed reservation for one bounded
   access wins over both. An arbiter grant for a COPY is one bus transaction. Each channel
   retains at most one source word across grants.
4. Once granted, an ordinary transfer uses existing latch/wait/complete timing: 3 edges for
   RAM and graphics, 2 for peripheral MMIO, and 4 for CPU ROM reads. A bounded sequencer transfer
   can delay a CPU issue by at most its two remaining edges after it latches. A critical RAM
   word can displace a CPU issue for all three edges. Report aggregate displacement separately.
5. A CPU graphics access already held by a Blitter operand lock can wait for more than a
   million edges. Use its existing target lock comparator to certify a side-effect-free
   wait on the ordinary bus reply path. Propose a v8 reply code for LOCK_WAIT, valid with
   READY low after the normal graphics wait edge. This attempt gives up its physical hold,
   with no read data or side effect. The CPU receives the same logical wait as before and
   retains the request, purpose, waited count, and sampled operands in one internal parked
   record. A certified attempt permits at most one guaranteed grant before the CPU request
   reoccupies the existing physical latch. If re-presentation would be delayed by that
   in-flight grant, it wins the next issue opportunity once that grant completes. The
   re-presented CPU request uses its saved wait phase, re-resolves its mapping, lock and
   device refusal, and may complete exactly once. If the lock clears during the granted
   transaction, that retry sees the newly available target. If it is still locked, only
   another certified reply permits another grant. When there is no wanted guaranteed work,
   the CPU keeps the latch and retains the existing edge sequence. Retain legacy CPU event,
   wait, refusal and IRQ behavior through the compatibility entry points. Ordinary READY-low
   responses, unprobed holds, and writes that may commit cannot yield. This protocol needs
   an edge and RTL proof before claiming saturated guarantees. The qualifier can use the
   existing response path. An alternative with the current READY wires treats post-preamble
   READY-low from specified graphics endpoints as a certificate only if v8 rules out every
   other wait cause there. Either encoding changes v7's physical hold-until-READY rule for
   that exact case. There is no hidden target probe while another address is latched.
6. Sequencer accesses cannot hold the main bus waiting on device resources. Preflight locks,
   seals, queue state and other target rules at the terminal edge without changing state on
   failure. A busy supported destination releases the port and retries later in normal class,
   or ends with Busy where declared. Invalid, refused and unmapped accesses fault the channel,
   never enter a CPU vector or touch the CPU's latest/first refusal registers. The sequencer
   does not support a blocking peripheral transfer wrapper.

An advancing edge that enters HALT or an unvectored fault still honors an already committed
bus response and the ordinary device tick. Do not latch a new sequencer request on that edge.
Preserve any uncompleted sequencer transaction and its pipe state frozen. Later terminal run or
step calls report zero advanced edges, with no new access, sample, WAIT, deadline or IRQ event.
A snapshot of that state restores frozen, and reset or successful program load aborts it
without a late commit. A vectored trap still advances normally. WAITIRQ is also advancing
virtual time, with sequencer transfers and events allowed throughout the park.

Normal service remains best effort on a saturated machine. Propose deterministic rounds in
channel order 0 through 3, granting up to eight normal transactions per visit. Skip unready
channels. A channel that uses up its visit yields until its next turn even if higher priority,
so a continuously ready channel waits behind at most 24 other normal grants. Guaranteed
traffic does not consume the round budget. Charge command fetches and COPY halves to the
budget, with lock-refused terminal bus attempts charged as one grant. Cap guaranteed admission
to one global timed reservation per 16 edges. Keep at most one critical PCM refill in flight.
Critical status ends at 64 buffered words, and sustained demand then follows the audio sample
rate. Each new urgent WAIT action requires normal command fetches again. Publish separate
maximum single-collision, sustained guaranteed-bandwidth, and best-effort metrics. Normal
progress requires normal opportunities.

### Commands, isolation and lifecycle

Lists are aligned pairs of little-endian words in a bounded RAM extent. Propose an opcode and
mode in the first word plus an immediate in the second. Put full COPY endpoints/count and
STREAM configuration in indexed fixed-size records with a bounded count. This preserves two
words per command and full guest addresses. Freeze field encodings, reserved bits, length
maxima and the descriptor-read accounting in MMIO v12 before hardware and kernel implementations
fork. A candidate sequencer control page is `F005E000–F005EFFF` inside existing peripheral MMIO.
Its CPU-owned state is addressed through the normal MMIO access contract (latch and one response
edge), with an internal decode at completion. Allocate final page offsets with tests for
previously unmapped addresses and the legacy/native refusal profiles. Sequencer lists cannot
target the control page.

| Command | Admission and effect |
| --- | --- |
| `MOVE` | Aligned 32-bit write to one enumerated register, under the existing device value and direction rules. |
| `WAIT` | Absolute edge or sound-frame count, next vertical blank, Blitter idle, or stream level. Time operands use a forward half-range and defined wrap. A physical raster-row condition needs a row-phase contract and is gated below. |
| `COPY` | Checked nonzero word count and endpoints of a named device range and a declared RAM range. Validate each actual access after widened end checks. A refusal preserves prior committed words and reports the failing word/endpoint. Exactly one direction is admitted per record. |
| `STREAM` | Bind the single PCM FIFO sink and an admitted ring. The channel stays streaming until stop, close or fault. |
| `SIGNAL` | Set the selected channel event and assert the shared IRQ. A prepared adjacent WAIT/SIGNAL can raise on the event edge. |
| `LOOP`, `JUMP` | Aligned pair index inside the same command extent. Propose one counted LOOP context per channel with no nesting. Each jump consumes at least one command dispatch edge and still yields under the quantum. |
| `END` | Terminal successful status. No further access until a fresh generation starts. |

START acceptance only admits the list and its bounds. The engine still has to fetch and
validate a timed WAIT and its adjacent action before it reports the reservation armed.
Command fetch before arming is normal service. Under a CPU workload with no empty edges it
can remain pending indefinitely. An absolute WAIT whose arm cutoff has passed reports a
late-arm status without performing the action. Use guest timeout/cancel for acceptance without
progress. A guaranteed startup would require a separately bounded bootstrap grant and is
outside this proposal. A branch, transfer,
or descriptor fetch after a generic WAIT is subject to normal service and has no timing claim.
The kernel rejects structurally invalid lists and incompatible authorities, copies or
normalizes lists and operand descriptors into driver-owned RAM, and publishes immutable bounds
to hardware at START. Hardware validates command and descriptor index, actual endpoint, alignment,
extent, permissions and arithmetic on use, including after restore. Disallow active list or
descriptor overlap with writeback ranges. For RAM sinks use driver-owned admitted buffers.
Keep every DMA extent out of CPU stack, program text, managed pair and kernel metadata
ranges. This prevents DMA reads of dirty stack-cache words whose RAM copy is stale.
A supported RAM write must snoop the prefetch queue and stack buffer with the existing
`fetch_snoop_write` and `stack_snoop_write` semantics, before a newly admitted CPU instruction
could consume affected bytes. If the initial implementation cannot provide this ordering,
block RAM sink admission until it can. Own CPU stores to published source descriptors or ring
payload after publication violate the cooperative kernel contract. These protections do not add
an MMU or establish isolation from arbitrary native programs with raw RAM/MMIO access.

Every channel has a state and generation, an owner-authorized target/range table, an error
code and failing address, and event status. A stopped or faulted channel cannot transfer.
Stopping rejects new grants and drains or cancels the single recorded in-flight operation
exactly once. Propose no additional destination commit after the cancellation edge if it
had not already completed. A terminal status publishes only when no channel request or
dependent privileged handoff can write again. The owner may revoke the logical session
immediately. Retain physical buffers and device reservation until the drain barrier. Observe
generation on status/ACK, reuse and restore paths. A failed open or rejected snapshot
leaves current reservations intact. Full machine reset and native image load clear pending
requests, reservations, sequencer status, sequencer IRQ and PCM FIFO, with no post-reset commit.
A successful CPU program load resets the CPU clock and must also cancel the sequencer and clear
its PCM ingress and IRQ state. Unrelated sound, video and disk device state persists as in
`load_program`. CPU-edge deadlines then start in the new CPU epoch, while sound/VB conditions
use the preserved device clocks. A rejected load changes no state. Require a joint reset/load
hook for attached machines. Device-only reset and isolated CPU reset keep their component scope.
ROM load still uses its idle precondition and checks the physical latch and parked logical CPU
request before changing bytes.
On successful program load discard a sequencer-owned pending display bank and cancel its linked
pending Blitter queue. An already admitted Blitter entry may finish under existing cancel rules,
using only device scratch and surfaces. Retain the corresponding device reservation until it
retires. Full reset clears that device state. No sequencer-owned bus transaction can commit
after either load or reset.

The sequencer has its own IRQ source, proposed bit 8. Channel status/ACK is independent of the
existing sound, video and Blitter sources. A new event on the same edge as ACK survives.
To avoid an event between channel ACK and central ACK going missing, keep the source
assertable from unconsumed local status at device tick. Coalesced events carry status and
generation. Kernel wait tests/consumes under its IRQ lock, blocks atomically with a recheck,
and removes dying waiters before task slots are reused. An exact device event on E is sampled
by a parked CPU on E+1. Guest handler dispatch, scheduler wake and userspace work have their
existing latency.

### PCM stream and timed effects

Sound authority covers only the reserved voice/register range and separately admitted sample
memory. The legacy SRAM data port changes one shared auto-increment cursor on reads and writes.
An admitted SRAM COPY needs a fixed offset range and a cursor-independent, explicitly timed
endpoint using the existing memory service. If that cannot fit the port budget, defer SRAM COPY
and retain the existing CPU upload path. A raw list cannot use address/data MOVE pairs to redirect
another user's transfers or reach outside a grant.

Use one 256-word on-device ingress FIFO, distinct from the already existing host PCM
output ring. Pack low half signed left, high half signed right, and consume one word per
existing 44.1 kHz sound tick. Mix both sides before existing master gain and clamp, with
sufficient signed headroom. Expose sample count, FIFO occupancy, an underrun flag/count and
ring head/tail state. On an empty enabled tick emit zero from the new voice and record
underrun. Keep the legacy mix bit-identical when the voice is inactive.

The power-of-two bounded ring uses wrapping monotonic producer/consumer word counters.
Difference must never exceed capacity. The producer writes payload, then publishes tail by
MMIO. Only committed tail advances the hardware's readable range. On successful RAM read
completion enqueue data and advance head before sound consumption on that edge. A half-full
notification occurs once per downward crossing, is rearmed on the upward crossing, and is
recheckable via occupancy. Independent status reports start/stop, empty, and faults. Preserve
ordering at the full boundary and reject a tail that rewinds or outruns capacity without
modifying committed state. Pin or broker the backing storage for its entire active life.
Report list accepted, STREAM bound, priming, and playback running as distinct states. Binding
requires a normal command fetch. A CPU that occupies all empty edges can prevent it indefinitely,
so callers can time out and cancel. Once bound, committed PCM refills the FIFO even while the
voice is priming. Start after at least 64 FIFO words are resident, or wait for the producer.
Short finite playback uses an explicit start/drain mode that admits a shorter declared clip
and closes playback with the final word before the next tick could report an underrun.

The guaranteed service claim starts after priming and requires committed data through the
refill deadline. From a sampled critical threshold, provision a 12-edge first-word service
budget. Account for up to three presented edges of a previously latched CPU ROM access,
one three-edge reserved MOVE, up to two edges to physically reissue and sample the parked
CPU request, and the three-edge PCM RAM read. Take the larger path when endpoints are
mutually exclusive and check the remaining margin against the exact arbitration phase.
Define which edge observes a fresh tail and a FIFO threshold, including simultaneous
consume and enqueue. A continuously held Blitter lock can add a retry between every two
guaranteed grants, and must not stop delivery. With at least 362 edges per sound sample,
this leaves slack even when contention stays high. Claim the bound only after independent
edge fixtures cover phase alignments and the certified reply/retry protocol.
Empty or late producer data may underrun. Guard the empty-to-ready tail case. The producer's
ability to refill also depends on CPU service, so measure scheduling and producer slack.

Define the event phase before device mixing/latching and emit SIGNAL during its target
event edge, if armed. A post-event timed MOVE is bounded when it was decoded early,
its destination has no blocking state, and the single reservation was admitted.
Propose a 12-edge external MMIO completion allowance after release, covering the current
ROM transfer (3 presented edges), one subsequent arbitration opportunity and the 2–3-edge
MOVE. Reserve a full 16-edge window to avoid collisions with another admitted timed MOVE.
A late decode, overlapping admission, invalid target, or missed deadline yields a
distinct status and no late timed write. If condition-dependent actions have no
predictable release, only prepared SIGNAL and best-effort MOVE are initially supported.

For a tracker to change the intended mixed sample, prepare the allowed synthesizer
write before the target and reserve the preceding 12-edge window. Bus commit must
occur after the previous sample and before the target mix, accounting for same-edge
bus commit before sound tick. Choose only next-sample effects such as admitted voice
control/parameter words. Other guest accesses can observe the early programmed register
value. One admitted write per target sample is the baseline exact-sample contract.
Admission of same-sample chords or multi-register events requires a bounded batch port
or a wider proven reservation and a stated conflict policy. A late/malformed tracker
action reports a miss and does not change a subsequent sample. If exact device effect
and bus register readback must coincide, design a prevalidated intent applied in a
dedicated pre-mix phase and verify its FPGA write-port budget. Do not claim sample
accuracy for a generic WAIT detected after the sample. Keep existing LIBSND scheduling
and fallback for patterns outside the hardware timing envelope.

### Graphics ownership and publication

On [the existing video tick](../../../hardware/devices/video_frame.c), the bus commits
before the render/Blitter ticks. Vertical blank then latches display registers and
palettes, publishes the completed scene and buffered page, starts a vblank-armed
Blitter queue, increments FRAME and raises IRQ. Preserve that order. A WAIT observed
at E makes ordinary bus work eligible after E. A write from that work to a vblank
working copy first appears at a later vertical blank. Publish in the intended frame
by completing preparation before E and arming an existing publication operation or
a verified additional commit point.

| Target family | Proposed authority and publication |
| --- | --- |
| Presentation, glyph control/font/origin, raster region table and scene palette | Use one owned, finite staging bank. Five presentation words, three glyph control words, 64 region words and 256 palette words total 328 words (1,312 bytes). Snapshot the baseline or require a complete group upload before ARM. A bank selector makes the completed group the working source before the latches on E. A miss or cancellation keeps the old bank selected and reports status. The FPGA can switch a selector, using existing registered latches or parallel flops for the register subset. It does not copy 328 words through a write port in one edge. |
| Display and scene Copper lists | Upload to the inactive bank, validate via existing Copper rules and select only when complete. The display selection latches at vertical blank. The scene selection latches on SUBMIT. Keep active-bank seal/refusal and row order. Continue per-row display effects through Copper. |
| Glyph map, glyph RAM and legacy raster palette | The display reads these live, even though glyph control has working/display copies. V1 allows background writes only to owned non-visible storage or with the plane/pass disabled, and provides no atomic live glyph-row replacement or live raster-palette batch. Such an update needs banked/latched data, or a hardware-timed blank window with a measured port budget and an owner decision. |
| Buffered drawing, scratch, tile/map/sprite uploads | Use owned hidden or staging areas. Keep renderer Busy, Blitter operand locks, direct-vs-draw/flip lifetime, and scene SUBMIT freeze. Only existing publication mechanisms make prepared assets visible. Exclude unrestricted front-buffer and mode writes. |
| Blitter arguments and queue | The sequencer may trigger a validated queue after its scratch descriptors finish uploading and are sealed by the guest driver's reservation. Blitter starts at its existing phase after the page flips. Its 48-edge fetch reads scratch halves directly, so validate allowed source/destination/ranges, concurrent scratch writes, and queue authority until Blitter end/cancel. A queue kick can report Busy in STATUS with bus READY. Preserve prior work on refusal and return the result to the owner. Prevent late starts after release. |
| Scene lease, virtual consoles, GUI | Match the task's actual resource claim. The existing build has graphics acquisition and vcon, while scene lending is separate in [ADR 0028](../../adr/0028-gui-session-support.md). When integrated, graphics ownership changes cancel channels before save/reset/restore. A scene lessee may not retain display, region, glyph, Copper or Blitter authority that belongs to the shell. Existing text and console paths use no sequencer channel. |

During a display reservation, supported CPU/GUI setters for the same four groups return Busy
or serialize through the same owner before choosing a target VB. An overlapping raw MMIO write
must have a defined rejection or staging-invalidation result. It must not silently change a
committed bank on the chosen VB. Blitter/renderer operands and scratch descriptors have separate
reservation ranges, and conflicting launch or upload returns Busy. A pre-armed Blitter queue keeps
its normal retire/flip order and cannot be used to publish a partially written staging bank.

Raster-row WAIT is a separate contract within the specification gate. The emulator
has a frame accumulator and composition-time rows, with no guest-visible beam phase.
Possible definition is a rational row phase derived from 16 MHz/60 Hz and a
frame-latched active raster geometry. Define row zero, final row, blanking, raster
switches, and FPGA correspondence. Until accepted, use the display Copper for row
changes and reject the row wait mode. A row-based interrupt would be an exact
sequencer event, with normal CPU IRQ and handler latency.

### Guest control and host surfaces

- **Kernel.** Extend the [kernel ABI v6](../../../spec/abi/kernel-v6.md) by appending exports and
  preserving shim indices. Propose SeqOpen, SeqClose, status/wait, and ring publication.
  Follow the scheduler's interrupt-lock ordering, sound and graphics acquisition, and
  BlitWait rechecks. Task-scoped authority must survive only as long as the task's capability,
  even though caller-program PagesTake runs and task/module unload lifetimes differ. Integrate
  task kill/trap/exit before sound and graphics release and before heap, pairs, load and
  deferred file-call transfer/release. Reuse allocation ownership and pin concepts in
  [heap.c](../../../kernel/heap.c), or broker dedicated ranges. Test pin/free and ID reuse.
- **C, HolyC32 and Lisp.** Extend [guest-device](../../../spec/abi/guest-device-v1.md),
  [LIBSND](../../../spec/abi/libsnd-v1.md) and [LIBGFX](../../../spec/abi/libgfx-v1.md).
  Use existing reusable device conventions, opt-in use, and capability detection for an
  older kernel. Build guest system-image packaging and demos that use normal APIs.
  Add typed Lisp catalogue signatures, marshalling, statuses, per-process resource handles,
  cancellation and unwind cleanup. Active DMA handles and buffers cannot be serialized into
  a Lisp band. Finish or cancel workers and release resources before save. Machine snapshot
  remains the mechanism that preserves active DMA. Verify Lisp native/cache and interpreter
  entry points and current MOD and Robo-Soccer behavior.
- **Low-level and host paths.** ABI 19 versions storage sizes, stable trace owner/channel
  identities, peek/status and a canonical full-machine edge entry point. Isolated CPU
  component and device-only tick APIs retain their single-component contracts. Route Odin
  scalar observation, monitor trace, debugger stepping and watchpoints, profiling, MCP
  runs and desktop batch execution through common C transitions. Existing bus-trace
  clients keep CPU events/fields. Additional owner-tagged telemetry is opt-in. Step and
  breakpoints must pause virtual deadlines and advance only on the same C edge as a run.
  Keep peek side-effect-free. Before a host debugger RAM edit, reject overlap with active
  sequencer ranges or require cancellation and drain, with no partial edit on failure.
  Report whether watchpoint events include sequencer-owned memory accesses. Headless and live desktop attach
  continue to use the same machine semantics. Existing asynchronous host input, PCM
  draining, video composition and disk image writeout interfaces keep their contracts.
- **Acceleration.** Extend `device_quiet_edges` and parked WAITIRQ accounting to stop before
  command progress, a grant/wait/retry/commit, ring visibility changes, sound/VB timing,
  local events, and a reservation. The initial correct path can execute scalar edges only
  while work is active, but must retain idle-machine throughput and demonstrate the
  accelerated path for active lists if the reference performance budget requires it.
  Use the same edge oracle across both paths. Preserve existing idle counter meaning on
  idle machines and report grant occupancy separately.
- **Snapshots.** Emit v16 with explicit little-endian fields. The CPU block contains the
  physical latch purpose/owner, parked CPU relation, channels and generations, partial command
  and descriptor, COPY word/count, list PC, loop, WAIT/timed state, bounds and arbitration
  counters. The device payload contains PCM ingress FIFO, mixer/sample state, graphics staging,
  bank selection and central pending IRQ. Kernel records and pin lifetimes travel as RAM.
  Version 12–15 loads keep their original validators and initialize new state at reset. Validate
  CPU ownership, next access endpoint, device selector/IRQ relationships and active stream state
  against FIFO occupancy and status before committing CPU, RAM, ROM or device replacement. A
  failed restore changes nothing. Preserve boot-load/reset and component state APIs. Host
  benchmark counters remain nonarchitectural.

### Deferred disk design

Disk MMIO is a separate, kernel-owned arbitration domain today. The FAT v3 path serializes
sector staging, command issue, IRQ and task lifetime. Exclude disk registers and buffer
from v1 target admission and prove existing read/write, raw image export and replay behavior
unaffected. A later design must bind disk ownership, in-range LBA runs and read-only
authority to an admitted sink, model the sector buffer and busy/cancel/update ordering,
keep FAT chain and cache locks coherent, define batch completion and ring backpressure,
and update snapshots and IRQ behavior. It may COPY sectors to RAM only after the RAM
snoop and pin contract is delivered. FAT image layout remains [v3](../../../spec/disk/fat-v3.md)
unless that work can show a separately approved format need.

## Integration and verification map

| Boundary | Main owner today | Evidence required from the implementation |
| --- | --- | --- |
| Issue, address decode, READY/refusal, completion | CPU bus unit / units, memory machine runner, device bus and graphics windows | Independent edge traces with CPU own, fill/spill, prefetch/ROM, wait-lock, active Q ownership, release, reset, trap and WAITIRQ. Preserve architectural CPU state for inactive Q. |
| Commands, limits and coherency | CPU fetch/stack, new Q/channel state, guest driver | Invalid lanes, alignment, overflows, forbidden targets, invalid command modes, partial fetch, register refusal, CPU-RAM alias, strict native context, cancellation and rollback boundaries. |
| Audio ingress, output and tracker | Sound tick/mixer and guest LIBSND | Known PCM vectors, no new legacy amplitude changes, ring wrap/full/empty, startup and drain, underflow/recovery, sample timing and rate on a saturated and lock-parked CPU. Distinguish host queue loss from guest ingress underrun. |
| Display and dependent engines | Video frame/Copper/Blitter, graphics lease, LIBGFX | Previous/next published frame pixels, cancellation and target-frame miss, early/late latch, live-memory boundary, queue half ordering, lock/seal, lease handoff and old device clients. |
| IRQ and lifecycle | Device IRQ, kernel scheduler/timing/events, task/unload/heap | Clear-and-set same edge, shared-source handling, sleepers, kill/trap/reset/drain, generation reuse, dependent resource handoff and fixed old kernel export addresses. |
| Replay and tooling | C machine runner, Odin machine/bindings, monitor, desktop, MCP | Raw state and events scalar vs batch over varied chunking, partial in-flight snapshots, corrupt alias/state rejection, real v15 and older inputs, debug trace order and clean legacy IRQ output. |
| FPGA feasibility and performance | FPGA roadmap, C oracle, bus-idle/performance benches | Bounded comparator and local register storage, FIFO BRAM and port accounting, RAM/ROM wait-service, gfx/video/audio concurrency and row-phase mapping if chosen. Replay VCD-compatible fixtures against a future RTL model. |

Use behavioral assertions for deadline, no-unintended-side-effect and architectural equivalence
tests. Extend the existing benchmark tooling with sequencer grant class, occupied edges, CPU
stall distributions, MOVE jitter, FIFO minimum, underrun and latency under contention. Compare
off/on runs for Robo-Soccer, the 1024×768 panel, tight ALU/prefetch loops, MOVEW/MOVER, and
max-duration legal graphics lock contention. Run performance workloads alone. Host p99 and
guest throughput are reported measurements, distinct from edge-invariant assertions. The
[FPGA roadmap](../../fpga-and-verification.md) still identifies RTL as future work. SDRAM
service under concurrent scanout, Blitter and sample playback must meet the edge bounds
for hardware acceptance. Account for the faster private 16-bit Blitter scratch fetch and
staging RAM ports separately from the main-bus protocol.

## Owner decisions before freezing the implementation specs

The owner has chosen internal bus-unit arbitration with one physical latch. The CPU remains the
sole external master, so ADR 0017 stands. The specification changes need to record this correction
in ADR 0032. V1 has no scheduled lookahead in this design. The following remain proposed.

| Decision | Proposed disposition |
| --- | --- |
| Lock and stall behavior | Adopt certified parked-Blitter access and bounded critical service. Specify how the bus unit observes the pure lock predicate without a new external master or port. |
| Deadline capacity and priority | Adopt 8-grant normal quantum, a one-access WAIT promotion, one timed reservation per 16 edges and 12-edge service budgets subject to the edge proof. Reject overloaded timings explicitly. Confirm whether tracker v1 needs multiple writes per sample. |
| Visible graphics and row timing | Use staging for supported VB-latched groups. Confirm whether live glyph/palette publication needs added banks, and whether a raster-row clock belongs in v1. |
| Target scope and fault surface | Approve the explicit target/range authority, immutable driver-owned descriptors, and cooperative guest model. Exclude raw IRQ, kernel structures, MMIO-to-MMIO and disk from v1. Confirm whether RAM sink and SRAM COPY admission can land with their coherence and port requirements. |
| Versions | Use bus v8, peripherals v12, C/Odin ABI 19, snapshot v16, and an appended kernel ABI. Freeze precise encodings and source-to-spec mappings together, before parallel work. |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
