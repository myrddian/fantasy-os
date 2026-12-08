<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel ABI v7

Kernel ABI v7 appends a task-owned interface to the four sequencer channels of
[peripherals v12](../devices/mmio-v12.md). It extends [kernel v6](kernel-v6.md)
without changing its shim addresses, info block or task record. The original
sequencer exports follow `BlitWait`, the glyph plane's v6 export, in the order shown.
The later `SeqStopStatus` export follows the pipe exports, up to `PipeOutput`, and the GUI
calls of v6 follow it ([kernel v6 exports](kernel-v6.md#exports)).
`SeqPrepareGraphics` and `SeqStartGraphics` follow the GUI calls.
Portable libraries discover optional shims with the existing SymLookup and call
them indirectly through the returned addresses. A missing required shim makes
the sequencer unavailable. Optional paths on older kernels use no hard imports
of these names. New v7 kernels target the v12 machine. A kernel
binary targeting the earlier machine remains available, and existing v6 guest
binaries retain their v6 services when run on v12.

| Export | Contract |
| --- | --- |
| `I32 SeqOpen(const SeqConfig *config)` | Validate and copy a job, start its channel, return positive opaque handle or a negative result |
| `I32 SeqClose(U32 handle)` | Revoke this job, cancel attached work and release when the channel has drained |
| `I32 SeqStatus(U32 handle, SeqStatusInfo *out)` | Copy the current job status to caller storage |
| `I32 SeqWait(U32 handle, U32 mask, U32 timeout_ms, SeqStatusInfo *out)` | Consume matching events, or wait up to the given timeout |
| `I32 SeqData(U32 handle, U32 *base, U32 *bytes)` | Get the dedicated writable DMA range, or return both outputs zero |
| `I32 SeqPublish(U32 handle, U32 tail)` | Publish a PCM producer tail after writing its words |
| `I32 SeqFinish(U32 handle)` | Seal the accepted PCM producer tail |
| `I32 SeqStopStatus(U32 handle, SeqStatusInfo *out)` | Stop a sample-batch job, return the stable terminal status and revoke the handle |
| `I32 SeqPrepareGraphics(const SeqConfig *config, const void *source)` | Reserve a graphics job, copy its list, descriptors and source data, and return a positive handle before starting its channel |
| `I32 SeqStartGraphics(U32 handle)` | Start the specified prepared graphics job without copying its source again |

Header names are `SeqConfig` and `SeqStatusInfo`. Their fields are u32 words in
the order listed. `SeqConfig` has the caller pointer to list words, list count in
pairs, caller pointer to descriptor words, descriptor count in four-word
records, DMA data byte length, authority bits, graphics scratch base, scratch
byte length. Pointers are 32-bit guest addresses. In guest COPY and STREAM
descriptors the first word is an offset in the new data allocation. The kernel
adds the new base after validation. The kernel snapshots guest input bytes at
admission into dedicated driver-owned RAM, then programs the copied addresses
and checked bounds. Data storage starts zero and remains volatile to the job.
Descriptor and list memory is not returned through the API.

`SeqStatusInfo` has generation, state, error, events, pair index, operation progress,
error address, stream head, stream tail and stream capacity, in that order,
as represented in the hardware bank. Wait masks are nonzero subsets of the
v12 event bits. `SeqWait` returns a status snapshot with the pre-ack event
bits, then consumes only the requested matching bits. Zero timeout polls.
`FFFFFFFF` requests an indefinite wait. Finite timeout values are 1..`7FFFFFFF` milliseconds.
Other values are invalid. Measure unsigned elapsed TimeMs from the initial
locked check. TimeMs advances in kernel ticks. A check first snapshots the
union of the kernel's retained local event bits and live hardware EVENTS for
the handle generation, and prefers a matching event or terminal job to a
simultaneously observed timeout. Return 1 on timeout or an unsatisfied poll,
with the observed status and no event consumed. Return 0 on matching event or
terminal state, with the pre-consumption snapshot. An idle task may poll only. Terminal
state without one of the requested event bits also returns its status, so a
waiter cannot sleep beyond the job's terminal state. Any terminal job, including
a successful one, still occupies its channel and resources until closed.

Return -4 for invalid arguments or a stale handle, -1 for denied authority,
-6 for a busy device or channel, and -3 for insufficient memory. `SeqOpen` and
`SeqPrepareGraphics` return the handle on success. `SeqWait` returns one on timeout.
Other successful calls return zero. A handle encodes a
nonzero per-slot generation and 2-bit channel, and only its granting task may
use it. Encode `(generation << 2) | channel` with generation 1..536,870,911,
skipping zero on wrap. Reject a mismatched generation or owner before touching
hardware. The kernel's handle generation persists across a channel recycle
and is independent of the full-width hardware start generation. The kernel
validates all supplied memory extents before reading or writing them. A failed
open releases partial allocations and leaves hardware untouched.

The kernel checks current sound/graphics ownership and related video authority.
A neutral job can signal and wait. A graphics owner may register a scratch
slice already allocated for its job as specified by v12. The kernel holds that
reservation against reuse through STOP and dependent queue drain. A SOUND job
uses only its allocated voice mask. Two live jobs cannot use the same voice.
The kernel brokers DMA allocations from dedicated pool-owned runs. They are
never executable and may not be released through the caller's PagesGive.
Live driver-owned runs persist through task exit, module unload and deferred
file-call handover until work is stopped and cannot reach the old bytes.
Reaping a task cannot leave a runnable channel or transfer authority to a reused
task slot. SeqClose returns zero after revoking the public handle and sending STOP. It
does not wait for a previously started Blitter entry. Backing storage and the
slot stay assigned to the revoked job until STOP and dependent drain complete,
then the kernel reclaims them even if the original caller no longer exists.
The kernel treats a later call on the revoked handle as stale. `SeqStopStatus` is available to
the owning task for [timed sample jobs](../devices/mmio-v12-sample.md). It completes STOP before
reading the terminal fields, so `progress` counts every committed batch. An already terminal
job returns its existing result. The handle is stale on success. Invalid pointers, handles,
and other job types leave the output untouched. A graphics handoff waits for dependent
Blitter scratch use to drain before passing ownership.

`SeqPrepareGraphics` takes `GRAPHICS` authority and a nonempty, word-aligned RAM
source covering `config->data_bytes`. COPY descriptors must select RAM-to-device
direction. The caller keeps the input extents stable through the prepare call.
The kernel allocates and reserves a channel and copies all source bytes before
returning the handle. The hardware channel generation is unchanged until an
accepted `SeqStartGraphics`, which checks the handle and current graphics owner
and starts the same job. The text-console hold refuses new preparation and start.
`SeqStartGraphics` returns -6 during a [scene lease](kernel-v6.md#the-scene-lease).
A rejected start preserves the reservation for retry or close. Status and wait
become available after start. `SeqData` rejects prepared graphics handles
throughout their lifetime. `SeqClose` and task teardown can
release the unstarted reservation without touching the hardware channel. A started
job uses the ordinary STOP and drain rules.

Mask and check source 8 in the normal kernel IRQ path after sound and before
the scheduling decision. Sample events and atomically register a waiter or
complete immediately under the IRQ lock. The interrupt handler takes generation-matched per-channel event bits
into the kernel latch, ACKs exactly those hardware bits, then ACKs the central
source. SeqWait observes the union with remaining live hardware bits, removes
only its matching consumed bits from the kernel latch and acknowledges those same
hardware bits if present. Recheck the channel after wake, handle timeout or close, and remove dying
waiters before reclaiming a slot. A hardware event at E first reaches the CPU
at E+1, with standard guest interrupt and scheduling latency.

A successful open reports admission only. It does not guarantee a fetch slot
or playback startup. Clients use status and finite wait or cancel on an
unproductive normal workload. Stream producer data is visible to the sequencer
only after SeqPublish accepts a tail. Raw native accesses remain cooperative.
No user-facing DMA claim substitutes for an MMU.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
