<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 sequencer system services

This extends the approved [ADR 0032 v1 contract](../../docs/adr/0032-sequencer.md).
It adds kernel-only disk and console work to [peripherals v12](mmio-v12.md) and
extends the private driver interface, channel inspection and snapshot layout.
It takes precedence over the earlier disk deferral and over the application-facing
reading of [kernel ABI v7](../abi/kernel-v7.md). The [bus v8](../bus/memory-v8.md)
edge order, arbitration and deadline proof carry forward. There are still four
channels and one physical transaction latch in the CPU bus unit.

## Ownership and normal calls

The kernel owns all four channels, allocates them for device services and makes
admission, fallback and cleanup decisions. Ordinary applications keep the existing
file, console, sound and graphics APIs, including their blocking, return, fence
and error semantics. They do not construct lists, supply DMA addresses, program
MMIO or acquire channels. LIBSND prepares stream jobs and uses timed synth jobs
for effects that fit the available timing and ownership rules. LIBGFX uses its
present path and existing fences to publish eligible changes at the same frame.
A driver keeps its software implementation for ineligible work and on old
kernels or hardware. Optional shims must be resolved indirectly on old kernels.

The backends include ordinary CPU word or byte transfers, [native block
instructions](../isa/native-v6.md#block-progress-and-faults) where their address
and device rules fit, and system sequencer jobs. The native block path needs no
channel, interrupt completion or deferred buffer lifetime. Select deterministically
from the profile, operation shape, ownership, published timing and channel
availability. Pin checks, controller status, wait ordering and the no-stale-write
barrier are correctness conditions. The cutoff for choosing `MOVEW`, another
applicable block operation, a CPU loop or sequencer work belongs to driver policy.
Choose these cutoffs from measurements and cover both sides in tests. They are
independent of the wire encodings and the 12-edge sound service bound.

The v7 `Seq*` shims serve the kernel and its companion libraries. Omit them and
their descriptor definitions from the normal application SDK. Development tools
may expose expert `MOVE`, `WAIT`, `COPY`, `STREAM`, `SIGNAL`, `PUBLISH` and control
flow lists through opt-in low-level tooling. A kernel expert harness that submits
a custom list uses the ordinary `Seq*` validators, the same ownership rules and
the same capacity. Neither that route nor a library's generic `SeqOpen` accepts
system authority bits. The disk and console drivers use a kernel internal path
that validates and pins their inputs under the relevant owner lock. Library close,
task death and a device handoff revoke access and wait out any writes before
reusing buffers. Raw native MMIO remains cooperative, as on the base machine.
These internal driver conventions do not create CPU privilege levels.

## System copy admission

A disk copy and a console row copy are two fixed forms of the existing `COPY`
operation. Internal launch supplies one descriptor at admission, so it needs no
RAM list or descriptor fetch for each sector or row. Status uses the ordinary
channel state, generation, error, progress and events. Word 0 of synthetic pair
0 is `30000000h`, a COPY naming implicit descriptor 0, and word 1 is zero. The
descriptor is `{DATA_BASE, device endpoint, word_count, direction}`. Its disk
form uses `F0054000`, 128 and 1. Its console form uses SYSTEM_TARGET, 40 for
text or 128 for glyphs, and 0. The final successful destination word advances to
pair 1, the synthetic `END` with words `(0, 0)`, and enters DONE on that edge.
The request interface remains ordinary read followed by write with one buffered
word.

All values are unsigned 32-bit words. Extend these offsets in the [CPU control
aperture](mmio-v12.md#cpu-control-aperture). Alignment, full lanes and refusal
rules carry forward.

| Register | Offset | Extension |
| --- | --- | --- |
| SYSTEM_FEATURES | Global `018` | Read-only. Bit 0 is disk copy, bit 1 is console row copy, bit 2 is [timed sample batches](mmio-v12-sample.md). Other bits are zero. |
| AUTHORITY | Channel `18` | System disk is exactly `00000004`. System console is exactly `00000008`. Either excludes the other authority and voice bits. |
| SYSTEM_TARGET | Channel `50` | Read/write while the channel is inactive. Expected disk LBA or exact console row address. Reset value zero. |
| CONTROL | Channel `24` | Write 4 to start a system copy. Existing STOP write 2 cancels it. |

A system START requires an inactive channel, a valid system authority, zero
LIST_BASE, LIST_COUNT, DESC_BASE, DESC_COUNT, GRAPHICS_BASE and GRAPHICS_BYTES,
and the exact DATA extent for the operation. A normal START admits only the
original authority values and requires zero SYSTEM_TARGET. FINISH is invalid
for system copies. START conflict returns BUSY, malformed configuration returns
VALUE, and both leave the previous generation, device state, events and memory
unchanged. Configuring an inactive slot has no device effect before START. An
accepted operation advances the generation under v12, clears previous terminal
state and events, and owns exactly one slot until its driver reaps it.

Hardware validates alignment and the complete bounded main RAM extent before
admission and rechecks its pending beat. The kernel must first prove and hold
the underlying eligible RAM allocation. Disk writes use the [bus v8 snoop
order](../bus/memory-v8.md#edge-phases). An access denied by a device returns a
terminal refusal rather than holding the physical latch. STOP, reset and
successful program replacement suppress uncommitted transfers. A STOP that
commits on the CPU bus is already past any prior sequencer bus presentation,
so no new beat of that generation can reach its destination after STOP.

Both types are normal requests. They compete for the same round of eight
normal grants per channel visit, including both halves of every word. Neither
borrows a certified lock wait or becomes urgent, critical or timed. A disk
buffer read and a text write take the ordinary two counted MMIO edges. A RAM
access or glyph row write takes the ordinary three counted edges. An existing
system request therefore fits the same at-most-two remaining presentation edges
in the [SQ00 proof](../bus/memory-v8.md#service-proof). Simultaneous system copies
add no obstruction class or cooldown state. With no other bus demand and no
other normal channel, the transfer portions take 640 edges per sector, 200
per text row and 768 per glyph row, counting each issue and its presentation.
These counts exclude the disk read countdown, driver setup and return.

There is no hard bound on normal grant opportunities under a saturated CPU.
A synchronous driver waits with interrupts enabled and permits other tasks to
run. Use a finite watchdog of 20 TimeMs units from the successful START, with
terminal observation taking precedence on the tick containing both outcomes.
This is a driver policy in guest time, subject to the existing scheduler and
interrupt latency. It does not make normal work a timed reservation. On timeout,
the driver commits STOP and verifies that the generation cannot still write
before continuing on the software path. It must not spin waiting for normal
grants under an interrupt lock. If the call cannot sleep, use the software path.

## Sector buffer to RAM

[Peripherals v13](mmio-v13.md) supersedes the fixed medium countdown. The existing copy phases and buffer ownership still apply.

Disk DATA is exactly 512 bytes and word-aligned. SYSTEM_TARGET must be less than
SECTORS. A successful disk START needs an idle disk controller and no other
disk claim. It sets the controller's LBA and admits the existing read command,
with its original disk countdown and data movement. The effective issue edge is
the START bus completion edge, and that edge's ordinary device tick proceeds.
The channel waits for that command's ready sector buffer with no latched read.
On the edge whose disk tick makes status COMPLETE, the phase-5 observer ends
the disk wait. Normal COPY requests can start on the following edge. Disk IRQ
source 3 still follows the existing block medium timing. It does not report
completion to the `FileRead` waiter.

The fixed descriptor reads the 128 words at `F0054000 + 4 × word`, in order, and
writes each to `DATA_BASE + 4 × word`. There is no disk WRITE command or
permission to change medium bytes. Protect the single sector buffer and its
LBA for that channel generation until DONE, ERROR or STOP. Reads of the disk
registers retain their ordinary behavior. During a claim, CPU writes to LBA,
COMMAND or the sector buffer return BUSY, before any disk side effect. A
conflicting second system START also returns BUSY. Only the claimed generation
can read a sequencer word from the completed buffer. On status INVALID or any
access refusal the channel reports ERROR and retains the count of destination
words that actually committed. Channel terminal events use existing source 8.
One DONE follows the last successful destination word. IRQ acknowledgement does
not move ownership or retire a channel.

Release the claim on its terminal transition. The driver acknowledges the
controller's actual status under the filesystem lock. STOP during the read-only
countdown releases the DMA claim and leaves the existing controller to finish
its ordinary read into the sector buffer. No RAM write follows. The normal
controller BUSY rule protects that countdown. A later driver settles any such
read before reuse, including after machine program replacement. Reset still
resets the controller. Medium write paths and the disk image format keep their
legacy behavior. Restore has enough state to resume the exact sector and word.

The kernel considers this path for ordinary `FileRead` and `FileReadAt` full
sectors on a validated FAT chain. It owns the filesystem lock from path/chain
validation through transfer completion and controller acknowledgement. The
interrupt handler acknowledges the sequencer cause and wakes the generation's
waiter without entering the filesystem or scheduler lock recursively. The wait
must not keep interrupts masked, even though the file lock stays held. At admission
verify the entire destination lies within one live, non-executable allocation of
the calling program's registered data runs or in an explicitly dedicated kernel
bounce buffer. The direct path holds that entire allocation against release or
reuse until terminal quiescence. The pin follows the same physical run and job
generation through the existing deferred file-call metadata handover. A metadata
owner change may not remove the pin or alter the admitted extent. The path
excludes stacks, other programs' storage, code/argument runs and page metadata.
A destination fitting the ordinary
FileRead range check but failing this pin test still uses the original CPU path.
Short or misaligned reads, partial head or tail sectors, boot, metadata and old
profiles use the old path. The `FileReadAt` return still reports the whole file
size as documented. Raw `DiskRead` retains its existing behavior.

On timeout or a recoverable channel error, stop and quiesce before replaying the
whole affected sector through the CPU path. The file lock and destination pin
span both attempts. Replaying the full sector overwrites any committed prefix
and never copies before or beyond the requested bytes. A genuine controller
failure is observed before COPY starts and returns the ordinary I/O error, with
the same progress boundary at previously completed file sectors. In this block
medium model, a validated completed READ cannot develop a later medium error
while its buffer is claimed. Observe sector-to-RAM completion before reporting
success or releasing the pin.

Task kill still defers under the filesystem lock. Trap teardown stops its channel
and detaches its waiter before the filesystem owner or any pinned run can be
reused. A task-reaping path cannot sleep holding the scheduler lock. It uses the
CPU STOP transaction as the RAM-write barrier and leaves an abandoned disk read
to the controller rule above. A teardown that cannot hand off metadata to a
continuing file call stops the job before reclaiming the run. Retain the stable
extent and job generation until the barrier, independently of task slot reuse.
A stale IRQ cannot resume a replacement task or free a reused slot.

## Console rows

This form copies RAM to one whole text row or one whole glyph map row. The
hardware accepts only these exact targets and aligned DATA extents.

| Target | SYSTEM_TARGET | DATA_BYTES | Words |
| --- | --- | --- | --- |
| Text RAM | `F0057000 + 160 × row`, row 0 through 29 | 160 | 40 |
| Glyph map | `F02A0000 + 512 × row`, row 0 through 95 | 512 | 128 |

It cannot write the font, cursor, palette, scene, region or configuration
registers. There is at most one console row claim across the four channels.
Only the kernel console presenter may admit a row. It checks the shown console
identity and repaint generation, and the current text or graphics-console
claim. A glyph job is authorized only for a graphics console that holds the
glyph plane. Its admission refuses BUSY while an ordinary glyph upload claim,
an armed PUBLISH or an enabled working or effective display Copper exists.
It is an explicit visible-row exception to the disabled-glyph rule for ordinary
COPY.

Start with an immutable aligned row in pinned console storage or a dedicated
kernel staging row. Bind it to the shown console, repaint generation and row
under the console lock. Hold the source and this logical destination until the
last coherent destination word or a generation-checked STOP. Hardware rejects
CPU or other sequencer writes that overlap the claimed destination row with
BUSY, before any bytes change. A text claim refuses changes to text MODE or
active raster. A glyph claim refuses changes to active raster, GLYPH_CONTROL,
GLYPH_FONT, GLYPH_ORIGIN and selection of an enabled display Copper. It also
refuses an ordinary glyph upload claim or a PUBLISH arm. Forced graphics release
cancels a glyph claim before altering ownership. These checks preserve the
existing no-alias rules for ordinary graphics jobs.

The process-context `Print`/console settle path may accelerate an eligible repaint
row; the ordinary call still settles its incurred repaint before returning. An
interrupt-time, idle, early boot, small direct cell or unsupported row operation
uses the existing synchronous implementation. Before a visible cell write into an
active row, a repaint restart, scroll mutation that invalidates the staged row,
console switch, console close or graphics handoff, synchronously STOP the old job
under the console lock. Advance the software repaint generation for invalidated
work and leave the replacement repaint pending. An obsolete late waiter cannot
advance the new generation's row cursor, draw an old cursor or release its source.
Recheck the new generation under the lock after a wait. On timeout or refusal,
finish the *current* eligible row by CPU after the STOP barrier and before
advancing its repaint cursor. This lets the timer and direct small writes continue
without taking a blocking sequencer wait. Rows become visible word by word like
legacy text/glyph writes and are outside the atomic [stage publication
contract](mmio-v12.md#vertical-blank-publication). A console transfer never grants
permission to publish staged display registers.

## Snapshot and host inspection

The [v16 CPU block](../snapshots/format-v16.md#cpu-block-v6) and device payload
retain their published sizes. Interpret per-channel formerly reserved word 41 as
SYSTEM_TARGET configuration. Word 42 is the admitted system kind, 0 ordinary,
1 disk, 2 console. Words 43–47 remain zero. Microphase 14 denotes disk ready wait.
The existing descriptor, pair, COPY progress, buffered word, physical request,
generation and flags encode every remaining edge of the job. For an active system
job `PC` is 0 and the admitted kind and exact RAM and device extents agree with
its authority, configured target and fixed descriptor. Store the synthetic COPY
pair in record words 16–17 and set both validity bits in word 27. The other flags
and adjacent words are zero. Descriptor fetch count word 21 is 4 and words 22–25
contain the exact inline descriptor. The COPY data buffer in word 26 holds the
read word only in COPY write phase and is zero in all other phases. `PROGRESS`
counts destination words that committed, including across a snapshot during
either physical bus half.

All terminal system states have inactive microphase and no descriptor fetch,
descriptor words, COPY data buffer, adjacent words or physical request. Retain the
admitted kind, result and exact progress. DONE has `PC` 1, both pair validity bits
and two zero END words, with progress equal to the admitted count. CANCELLED and
ERROR have `PC` 0 and the two valid synthetic COPY words, with progress strictly
less than the admitted count. All other flag bits are zero. A HALT or unvectored
FAULT can freeze a physical request in an *active* channel as in SQ00.

An active disk channel uniquely owns the controller and its sector-buffer claim.
Its target matches disk LBA, its operation is READ, and a disk wait phase at a
saved edge requires controller BUSY. A COPY phase requires COMPLETE. Reuse the
ordinary disk status, buffer and countdown fields in the
snapshot. After STOP a remaining countdown belongs to the old device behavior
and carries no DMA writer. An active console channel uniquely owns its exact row.
Its endpoint, progress and any single physical presentation must be reachable
from the saved phase. Validate ownership conflicts and ranges before installing
any candidate bytes. Controller and row claims derive from active channel state
and need no extra device or snapshot words. Kernel pins, wait generations and
repaint cursors are guest RAM. Versions 12 through 15 restore with the added
words zero. A development v15 save rejects outstanding or non-reset system-copy
state just as for the other sequencer state.

Extend [C/Odin ABI 19](../abi/c-odin-v19.md#edges-and-inspection) with a passive
query. It never issues a bus access, ticks a device, changes a pending bit,
consumes an event or advances a list.

```c
uint32_t cons32_machine_seq_channel(const void *cpu, const uint8_t *devices,
                                    uint32_t channel, uint32_t *words);
```

For channels 0 through 3 and an enabled sequencer, return 1 and fill 20 words.
Return 0 with output unchanged for an invalid index or unavailable feature.
A successful idle read contains an explicit idle state.

| Word | Value |
| --- | --- |
| 0–4 | Generation, state, microphase, authority, list base |
| 5–8 | PC pair index, pair-word validity mask (bits 1:0), current pair word 0 and word 1 |
| 9–12 | Wait reason, wait mode or zero, target low word, target high word |
| 13–16 | COPY progress, events, error, error address |
| 17–19 | System kind, whether this channel owns the physical latch, current physical request address or zero |

Use wait reason 0 for no externally observable wait, 1 for pending normal
bus opportunity, 2 for a physically latched request awaiting READY, 3 for a
programmed WAIT predicate, 4 for timed eligibility, 5 for PCM producer data,
6 for priming or draining playback, 7 for a targeted display publication,
8 for dependent Blitter drain, and 9 for disk ready. Prefer the physical-latch
reason when it applies, then the explicit phase reason, then pending normal
service. For a bound PCM job, reason 5 takes precedence over 6 if its ring is
open, FIFO has room and no committed producer word is available. A parked CPU
request never masquerades as a channel's physical request.
For programmed WAIT report the original mode and operand. For timed eligibility
report the unsigned 64-bit eligible issue edge, low word first. For display
publication report the target frame in the low word. For disk ready report
the LBA there. Other reasons have zero target and mode. Unfetched pair words
have zero bits and read zero. The synthetic pair uses list base zero.

The debugger displays all four channels from this view while paused or running.
MCP exposes it through a read-only `sequencer_state` tool with no arguments.
The result has `available` and `channels`, with four records in index order when
available and an empty array otherwise. The numeric fields are `channel`,
`generation`, `state`, `phase`, `authority`, `list_base`, `pc`, `pair_valid`,
`word0`, `word1`, `wait`, `wait_mode`, `target_low`, `target_high`, `progress`,
`events`, `error`, `error_address`, `system_kind` and `request_address`. Use the
boolean `owns_latch` for word 18. Use the same records and wait names in headless
and desktop attach, sampled together at one machine boundary. Display the PC,
command validity and wait condition together. Repeated inspection at a stopped
edge must be byte-equivalent and must not change a subsequent replay.

## Common list conventions and acceptance

Use aligned little-endian memory records, explicit completion and bounded
ownership. Inspectors should use the same terms for submission, engine,
position, conditional wait, completion, refusal and cancellation. Preserve
existing formats and timing. The [Copper](mmio-v5.md#copper-lists) uses two-word
row moves and END in selected graphics banks. Its row field supplies the timing
condition and has no per-list completion interrupt. The [Blitter queue](mmio-v11.md#queue)
uses linked fixed descriptors in scratch, can wait for vertical blank, and reports
queue completion through IRQ 7. The sequencer uses two-word RAM commands and
indexed descriptors, explicit WAIT modes and IRQ 8. Its completed work does not
replace a Copper frame or a Blitter result. A later format workstream can share
an assembler, validator presentation and inspection schema before proposing any
common byte encoding. Target-specific timing and legacy reader compatibility
are prerequisites for that proposal.

Acceptance includes normal audio playback and normal `FileRead` on the frozen
baseline, CPU fallback and new internally accelerated path. Compare ordinary
CPU copies, native block transfers where admissible and sequencer work on
small, crossover and large operations. Use real program audio, file and console
work in addition to component cases. Hold input, file bytes, PCM output,
deadlines, sample window and host conditions comparable. Measure setup, retired
CPU work, useful application work and elapsed time separately. Include driver,
interrupt and scheduler work. Verify actual system use through a separate
passive trace or observed completions. Capture underruns, returns, short reads,
file hashes and resulting sound and display state. Include repaint while disk
and audio are active, saturated-CPU fallback, and configuration-change or
task-death cancellation. Reproduce disk copy before the first word, during each
bus half, and at the final word across snapshot/restore. Likewise replay the
old-console/new-console handoff and both debugger transports without advancing
time. Document measured CPU savings for audio and disk, the chosen policy
cutoffs and workload costs. Keep wall-clock measurements out of deterministic
correctness tests.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
