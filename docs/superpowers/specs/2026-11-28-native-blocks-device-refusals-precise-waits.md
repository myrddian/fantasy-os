<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 native blocks, device refusals and precise waits

**Proposed.** This foundation supplies LIBC, LIBGFX, LIBSND and the shared Lisp device bridge.
Reconcile the reviewed Phase 5e tree with GitHub main, including U3 at `92223b2`, before
changing code. The Phase 5e implementation assigned native opcode `3D`, trap 13 and read-only
selectors 8–10 to the pair tuple. Its v5 image uses 417 non-HALT words through `0x1A3` and 94
dispatch entries. ADR 0020 is reserved for the shared library convention. Propose ADR 0021 for
block operations and ADR 0022 for the paired refusal and precise-time CPU/kernel amendment.

## Profile and shared registers

The owner selected an explicit v5.1 profile in the native v5 instruction family. The proposed
header is `43 33 32 4E 05 01 00 00`, spelled `.version 5.1` in assembly and selected by a
matching target option. Keep `__CONS32_ISA__` equal to 5 and expose an integer-valued
profile macro for conditional library builds. `05 00 00 00` still selects the reviewed Phase 5e
image. Validate reserved bytes and sizes before changing the machine. Existing C32N v1–v5 and
unprofiled C32U keep their exact images, bus classification, timings, trap codes and boot paths.
C32U remains container v2. The host installs the chosen profile with the control stores, and boot
pairs its objects and libc with that target. Reset starts the CPU in strict mode. The new kernel
boots with the extended profile and creates flagged-mode tasks.
Add exports after the existing kernel v3 table. Update the kernel interface, bus memory,
peripherals, processor, microinstruction and compiler specs together with C/Odin ABI v12.

| RDCTX selector | Name | WRCTX |
| --- | --- | --- |
| 0–7 | Existing context prefix | Existing rules |
| 8–10 | Pair base, cursor, limit | Via PAIRSET |
| 11 | FAULT_COUNT, saturating unsigned count | Write zero to clear all three sticky fields. A nonzero write replaces only the count |
| 12 | FAULT_FIRST, first refused bus address | Read/write |
| 13 | FAULT_KIND, first direction and reason | Read/write |
| 14 | FAULT_CONTROL, bit 0 strict | Read/write bit 0 |
| 15–16 | CLOCK_LO and CLOCK_HI | Read-only |
| 17 | Saved high-word latch | Read/write for context transfer |
| 18 | Latest own transaction refusal kind, zero on success | Read-only, valid for an uninterrupted helper |

Use indexed microcode access for the extended CPU registers. The M source field only has
codes 30–31 free. An indexed read and one indexed M-space destination can use an otherwise
unused A-address field in a restricted PASS_M word. An explicit clock capture source or
retirement rule makes the sample atomic. Specify exact encodings before implementation.
The profile gates both store validation and execution decode. Formerly illegal indexed words
remain invalid in unprofiled C32U import, control-store writes, snapshot restore and execution.
An extended C32U import requires explicit profile selection. Validate against that profile
before installing either store.

Preserve the eleven-word context prefix and append the four fault registers and the high-word
latch for a sixteen-word kernel context. Preserve both older compiler builtins. Switch with
interrupts off and restore the new context before installing DSP. Write FAULT_COUNT first,
then FAULT_FIRST and FAULT_KIND, and restore FAULT_CONTROL last among the fault registers.
This order preserves explicit saved FIRST and KIND values even if COUNT is zero. Ordinary
latch clearing is a single COUNT-zero write. A refusal with COUNT zero always establishes a
new first address and kind. Keep kernel-entry use of the clock latch transparent even when an
IRQ never switches tasks.

CLOCK_LO returns the low half of the 64-bit edge count at the start of its retiring edge and
captures the high half from the same sample at retirement. A stalled or suppressed read has
no capture effect. CLOCK_HI returns the captured high, initially zero, until the next capture
or context restore. Kernel time sampling saves and restores selector 17 under the lock so an
interrupt between a guest's low/high reads preserves that pair. Elapsed time still advances in
other tasks. TimeEdges64 publishes its pair only after validating both output words.

Write snapshot v10 with a versioned CPU block including the chosen profile, four sticky fields,
captured high, the latest own reply and current strict fault cause. Validate the stored fields and
any outstanding request before applying the snapshot. Import v8/v9 as legacy mode with empty
new fields and strict set. The global clock, microcode scratch state, bus/prefetch, pending IRQs
and RAM already contain the remaining state for interrupted blocks and queued alarms. Machine
snapshots still differ from Lisp bands, which contain Lisp-world state at a quiescent point.

## Recoverable device accesses

`REFUSED` is a terminal response from a mapped device and carries one reason. The decoded
operation changes no device state. A full-word read returns `FFFFFFFF`. Other read masks
return `FF` in each requested lane and zero in unrequested lanes, then use the instruction's
normal sign or zero extension. The response edge increments FAULT_COUNT unless it is full. The first refusal with count zero writes FAULT_FIRST and FAULT_KIND. Subsequent
refusals preserve that pair. Ordinary reads of CPU context observe pre-edge state. Encode kind
with a stable reason code and a direction bit, using the same format for sticky and current
causes. At reset the latch is empty and strict is set. Task startup sets strict off. Raw
WRCTX remains available and a kernel call changes the current task's strict setting.

| Condition | Result in the new profile |
| --- | --- |
| Address with no decoded word or byte, including retired voices, RAM_SIZE page holes, graphics gaps and ROM writes | ERROR |
| Bad bus mask, misaligned word, odd native halfword, access outside RAM | ERROR |
| Decoded register accessed in the wrong direction, including RAM_SIZE write, IRQ ACK read, PENDING write | REFUSED direction |
| Byte lanes aimed at a decoded full-word device register | REFUSED width |
| Invalid device values or reserved bits explicitly rejected today | REFUSED value |
| Busy disk buffer or write-side disk command/LBA, scene SUBMIT unavailable | REFUSED busy |
| Guest outbound mailbox full | REFUSED full |
| Render-owned tile/map writes, Blitter source writes and destination reads/writes, active Copper bank writes | REFUSED locked |
| A pending flip seals the current draw page against writes | REFUSED sealed |
| Disk invalid LBA status or legal BLIT_START command reporting a device-specific rejection | READY with its existing device status |

Decode address before testing transfer width, direction or device state. Then test width,
direction, value and resource availability in that order where more than one applies. Registers
that already ignore upper bits continue doing so. Record a row for each actual rejection branch
when the peripheral spec is written. Preserve empty FIFO or inbound mailbox reads that return
zero. Odd halfwords still follow the alignment ERROR path. An aligned halfword load uses its
existing full-word read and extraction, so a flagged refusal extracts `FFFF` before extension.
A halfword store uses two byte transfers. In flagged mode a refused low-byte write ends the
instruction without a high-byte write. If the low byte succeeds and the high byte refuses, the
low-byte write stands in flagged or strict mode. Decode and check the mapping on each transfer's
own response edge. Test the case where the mapping changes between bytes.

New refusals have the acceptance timing of their window, two edges on peripheral MMIO and
three on the large graphics window, including issue. Current video-window accesses already
wait an edge before resolving mapped locks and holes. Preserve legacy timings case by case,
including that wait. Prefetch, automatic stack fill/spill and return-stack transfers treat
REFUSED as ERROR. Poisoned prefetch remains inert until consumed. The refusal option applies
to explicit MEM requests only and adds no device-side bookkeeping.

Strict refusal updates the sticky fields on the response edge but suppresses architectural
retirement of the faulting microword. In native vectored mode, vector 7 latches the exact
address and cause of this access before microcode delivers **reason 14**. A genuine ERROR uses
reason 12. With vectoring off, strict refusal stops with Memory_Error. The vectored cause has
its own exception latch, distinct from the first sticky cause and latest transaction reply.
Ordinary handler memory operations leave it intact. Reset or the next vector 7 entry replaces
it, with zero kind for a genuine ERROR. Copy the kind into the versioned exception record at
entry so subsequent handler memory and nested failures cannot revise the delivered record.
Extend kernel crash reporting through a versioned record and keep old readers working. MCP
and the CPU pane expose raw fields and decode kind. Extend the Phase 5e guard only for an audited
reason-14 leaf and expose its exact cause through a versioned copy API. Keep the existing rules
for scheduler, kernel-lock, stack, bus-error and recovery-frame faults.

Use a compiler access helper that masks interrupts, executes exactly one explicit MMIO access
and samples the latest own reply before permitting preemption. This is the exact result even
at FAULT_COUNT saturation. Restore prior IE for a completed helper. Reading the sticky count
before and after a batch remains useful for diagnostics at counts below saturation. Libraries
retain the caller's first fault and count. Shared ownership claims still matter for retry,
MMIO ordering and batching.

## Microcoded blocks

| Opcode | Form | Unit |
| --- | --- | --- |
| 3E | MOVEW dst src n | Word copy |
| 3F | MOVEB dst src n | Byte copy |
| 40 | FILLW dst value n | Word fill |
| 41 | FILLB dst value n | Low-byte fill |
| 42 | OUTW port src n | RAM words to one aligned MMIO write port |

Reserve opcodes 43 onward. Maintain the single bus master. Use existing LOAD/STORE and
LOADB/STOREB micro-operations. A full chunk contains at most 32 units, with short aligned
counts taking the no-redispatch path within the same opcodes. Start MOVEB/FILLB with byte
transactions. Coalesce four only for an aligned RAM-only group if the exact fault and
progress contract is preserved. Keep a separate optimized fixed-size encoding contingent on
measured benefit over the internal short path. Address-size page alignment is unnecessary
for a short copy. A page-size move runs in bounded chunks.

Check three entries before consuming any. With count zero perform no data access or alignment
check. Word variants require word alignment as LOAD/STORE do. A misaligned operand uses a
faulting bus access before any copy/fill side effect, preserving reason 12 and its actual
address. Check arithmetic extent by subtraction before addition. Reject wrapped address ranges,
any operand range intersecting live data-stack homes `[DSP, DS_BASE)`, and a destination that
overwrites the repeating opcode word. Report trap 15 with zero progress. Checking every live
home excludes coherence spills even when a transfer would only meet a deep buffered entry.
Ordinary distinct compiled stack locals live on the return stack and may be copied. Diagnostic
memmove guarantees concern stable linear address mappings. Cooperating device clients hold
their claim for the transfer and avoid changing the draw page, mappings or port cursor mid-call.

A move whose destination starts inside the source range and above its start copies backwards.
Compare unsigned distance to the validated span. Forward progress advances the linear addresses
and decrements count after each successful store. For a backward copy the bases stay fixed and
the remaining count shrinks from the high end. The raw count is a 31-bit count plus an explicit
backward-mode bit at bit 31 for MOVE only. A raw MOVE may request that mode with nonzero count
and destination above source, including disjoint ranges. With no mode bit set, the usual overlap
test selects direction. A backward redispatch sets the mode bit so direction survives after the
residual ranges cease overlapping. Trap 15 rejects backward mode with a zero count, reversed
or equal bases, or any fill or port form. Language wrappers pass unflagged counts through
0x7FFFFFFF and receive an unflagged remaining count. OUTW checks that the source range is RAM
and advances only source/count. Its port is fixed, for example sound
SRAM_DATA at `F005B004`. The device advances its own SRAM cursor on each successful write.

At a chunk boundary the three operands carry progress and writing NPC to IR_ADDRESS flushes
prefetch and re-dispatches. The pending IRQ is naturally sampled before consuming that opcode.
Only the three stack operands persist through a switch. On either a read or write ERROR or
strict refusal, the failing unit is uncommitted and the architectural operands report its
position, with prior completed units visible. Validate the three stack homes are mapped RAM
before temporarily popping TOS to preload all three operands in the on-chip buffer. Apply
stack-only progress updates between stores and the next address access. This avoids a second
bus fault window while publishing committed progress. An address breakpoint hits at every chunk dispatch, including
resumption after an interrupt. `step_native` advances to the next native dispatch, which may
be another chunk or an interrupt handler. The existing native-count and breakpoint rules apply.

When flagged MMIO refuses a block access, stop before issuing any later unit or writing a
refused read's value. Propose one uniform result word, the unsigned count still outstanding,
or zero on completed transfer. The three input operands are consumed after reporting that
result. The result identifies the committed prefix or, for reverse moves, the committed suffix.
This lets OUTW resume from the first unwritten word without duplicating a successful port write.
Interruptible blocks guarantee residual progress and a generic refusal result. The transient
reply can be replaced by interrupt service or another transaction, so it cannot attribute a
long block's exact reason. Batch code uses the sticky latch only as a diagnostic, with the
same attribution limits as scalar batches. An exact scalar check uses the masked helper.
A bounded one-chunk wrapper may also capture exact reply under the same mask if latency allows.
C/HolyC and typed Lisp wrappers expose the progress contract. The standard LIBC functions
retain their normal returns and use block operations on ordinary memory.

Publish an edge table from the assembled paths before removing the scalar LIBC implementation.
A chunk's exact edge count is the sum of nonbus retiring microwords, issue-through-response
cost of explicit transactions (RAM 3, graphics 3, peripheral 2), and prerequisite waits for
resident/queued operands and boundary fetch. A redispatch adds the fetch after NPC flush, and
coherence traffic and beginning prefetch state can change the total. Report these terms
separately and pin measured cold/warm, full/tail and forward/backward paths with literal tests.
Six RAM edges per copied word is only the bus cost. Measure scalar and block copy/fill across the
application sizes and verify the worst admissible chunk latency. The current Lisp collector is
nonmoving mark and sweep. Use blocks for vector/string and byte-buffer work where roots and
pointer barriers are respected. Allocation and collector metadata continue to obey Phase 5e's
slice rules.

## Timer 1 and event waits

Leave Timer 0's 160,000-edge scheduler tick and existing sleep/time APIs intact. Timer 1 is
reserved for the kernel by convention. Under the scheduler lock, enqueue absolute two-word
deadlines in order with FIFO ties. Service Timer 1, sound and vblank alongside input and Timer
0. Sample `PENDING & ENABLE` at handler entry and process the recognized bits and all resulting
ready states before a single scheduling decision. Masked sources keep their pending state. Preserve the Timer 0 slice decrement and round-robin decision. A higher-priority
waiter can run at the first normal scheduling opportunity. Recommend an interactive priority
for time-critical playback when it can yield promptly.

- `TimeEdges()` returns the lower word since reset. `TimeEdges64(hi, lo)` captures both.
- `SleepEdges(n)` returns immediately for zero and otherwise accepts delays through 0x7FFFFFFF.
  `SleepUntil(deadline)` uses unsigned `deadline - now`. Zero or a past value in the comparison
  horizon completes immediately. Exactly 0x80000000 is ambiguous and invalid. Callers keep their
  requested future deadlines inside half the 32-bit modulus. Store the lifted absolute deadline
  with carry to the high word so ordering survives low-word wrap. Document the equivalent
  half-range invariant if ordering is implemented as modular u64 comparisons.
- `WaitFrame()` takes a FRAME sample and waits for the next changed count on behalf of any
  task. In the IRQ, acknowledge source 6 before reading FRAME and wake each waiter whose sample
  differs. A frame on the acknowledge edge reasserts the source in the later device tick.
  Repeated or coalesced IRQs are disambiguated by the counter. Return the observed new count.
- `SoundWait(mask)` accepts an owned, nonzero eight-channel mask. Consume and return pending
  STATUS bits already matching the mask with W1C before sleeping, leaving controller PENDING
  for its IRQ handler. Only the sound claimant waits and channels must have end IRQ enabled.
  On source 5, ACK the controller first, read STATUS next, intersect it with the waiting mask,
  then W1C exactly the returned bits before waking the waiter. With no waiter, leave STATUS
  intact. Bits outside the returned mask are preserved. A device event at the ACK edge can
  reassert PENDING. A same-channel event after the STATUS sample and before its W1C can coalesce
  with the old bit. An event on the W1C edge runs after the clear and sets the bit again.
- Unlink a task's alarm and device waiter before releasing its task slot, including kill and
  fatal trap paths. Reprogram Timer 1 when removing its head. Keep unrelated sound bits and
  waiters intact. A Lisp logical process waits through its shared dispatcher. A blocking
  kernel wait by the world task is appropriate only when the world has no runnable process
  and the wait cannot mask an earlier Lisp deadline.

Expire on device tick edge D by committing PERIOD P on edge E, with `P = D - E + 1` because
the configuration edge decrements the counter. PERIOD clears the timer's expiry bit only.
On Timer 1 service or a head change, disable the timer, independently ACK source 1 and then
arm the head if one remains. With the list empty leave Timer 1 disabled. For exact distant deadlines,
use a bounded kernel arming sequence with a known relative difference between the sampled
edge count and the accepting period-write edge. Enter the path through a fixed jump in RAM
to establish prefetch state, with operands resident, device timing fixed and interrupts off.
Pin the exact sample-to-write difference in edge tests including the 32-bit wrap. If the
deadline is already due in the locked decision, wake it there. For a future deadline too close
for the exact arming path, immediately program PERIOD 1 as the bounded fallback trigger. Its
accepting edge is also its expiry edge. The IRQ handler compares absolute time and re-arms
the head if still early. The task remains queued until a locked check reaches its deadline.
Record the fallback's lateness separately.
A device IRQ raised on D reaches the CPU no earlier than D+1. Native-chunk boundaries,
interrupt-disabled code and competing priorities add separate dispatch and run latency.
Check those latencies on measured paths instead of claiming the task runs on D.

## Delivery and verification

Land a shared encoding/profile check first. The block RAM microcode and CPU refusal/clock
reference model can then proceed independently. Integrate checked device blocks after the
refusal reply is available. Serialize changes to scheduler, task contexts and trap records.
Finish the alarms/waits node before migrating sound tempo and graphics presentation paths.

- Legacy C32U byte identities, cycle traces, old snapshots and existing device suites.
  New profile checks for invalid headers, unmapped and alignment behavior, both refusal modes,
  each mapped reason, repeated and saturated refusals, precise strict records, poisoned fetch
  and stack traffic, task switching and save/restore during a pending request.
- Literal block tests for equal/zero, both overlap directions across many chunks, misaligned bytes,
  word alignment and wrap, fixed-port progression, successful progress ahead of a true ERROR
  and refused read/write, debug breaks, mid-copy task switch and snapshot replay. Pin issue and
  retire edges for each class and test delayed IRQ with a full chunk. Prove LIBC/tail fallbacks.
- Exact edge traces for coherent clock samples crossing both low wrap and task preemption,
  Timer 1 accepting countdown and expiry, no early wake, multiple coincident alarms, deadline
  wrap, vblank and sound races around acknowledgement, priority and cleanup. Restore a machine
  with active alarms and compare audio, IRQ and runnable edges. Over long sound runs compare
  rational target tick deadlines with observed retirement and playback latency.
- Run `make test` and relevant desktop gates. Publish baseline and throughput from repeatable
  code and device cases. Run the wider suites before offering integration for merge.

## Decisions for the owner

1. Let block operations return a remaining-count word to expose flagged MMIO and exact OUTW
   progress. This changes the sketched void stack effect. Void blocks need a separate
   architectural result channel or must accept the risk of replaying an already-written port word.
2. Permit reason 14 in the recovery guard only for a reviewed, explicit device leaf. Keep the
   default library paths in flagged mode.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
