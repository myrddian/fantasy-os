<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Synchronous memory bus v8

[ADR 0032](../../docs/adr/0032-sequencer.md) gives the CPU bus unit a list requester.
There is one physical transaction latch and one external bus master, the CPU.
The address decode, lane bits and CPU refusal semantics of [v7](memory-v7.md) carry
forward except for the new [peripheral aperture](../devices/mmio-v12.md) and the
qualified retry described below.

## Edge phases

For every advancing edge E, execute these phases in order.

1. Sample the IRQ line from the preceding advancing edge. Present only the request
   already physically latched. The endpoint commits at most one response before
   CPU execution or peripheral ticking. Route the response only to the recorded CPU
   request or sequencer channel.
2. A successful sequencer RAM write updates memory and applies CPU stack and instruction
   prefetch snoops before the CPU can use either copy on E. Apply the normal
   stack snoop for the full word and the normal instruction prefetch snoop over four bytes.
   A sequencer error is channel state only. An accepted CPU result and its CPU-side
   observations keep their existing order.
3. Advance CPU execution. Denial of an own, stack or prefetch issue leaves that attempt
   unissued. In particular, a denied spill leaves the write-back cursor unchanged.
   Execute internal list phase transitions that do not issue a new request.
4. If the physical latch is free, choose at most one new issue as below. A latched
   request is presented starting on E+1. An ordinary completion or a certified
   LOCK_WAIT can free the latch early enough to latch another request on E itself.
   If CPU execution on E entered HALT or unvectored FAULT, issue no new
   sequencer request. Preserve any prior READY-side effects and freeze any
   unfinished sequencer transfer after the normal device tick.
5. Commit any fully prepared [local sample batch](../devices/mmio-v12-sample.md), then
   tick the peripherals, including audio mix and the existing video order. Resolve
   edge and newly true device wait events and local/central IRQ state. These events
   can make work eligible to issue from E+1. An armed exact SIGNAL can set local
   and central status on E. STOP, HALT and IRQ phase rules appear in
   [peripherals v12](../devices/mmio-v12.md).

The ordinary issue-to-response duration is two counted edges for a peripheral, three
for RAM or the large graphics window, and four for CPU ROM. A counted issue edge
precedes the first presented edge. READY on an edge permits a new issue on that edge.
Ordinary transactions continue to hold the physical latch while READY is clear.

## Certified graphics retry

The response `0000000200000000` (ERROR set, READY clear, and all other bits clear)
is LOCK_WAIT in the machine bus path. It certifies that a Blitter operand lock
prevented the addressed CPU access from completing. The attempt produces no side
effects or read data. The endpoint
can produce it only after the required preamble at an aligned, mapped raster or
graphics surface address and for valid request lanes. This includes the fast 640×480
raster range `F0000000–F004AFFF`, which has no initial wait edge. For a large graphics
window it can occur only after its initial wait edge. Other READY-low replies never
give up the physical latch. Device-only legacy helpers return ordinary WAIT for the
same condition. A sequencer access to a declared lockable graphics destination
receives a terminal LOCKED refusal after the normal wait preamble, without side
effects. A later reattempt is best effort and needs a fresh grant.

On a CPU LOCK_WAIT edge without eligible timed or critical work, retain the CPU
latch and wait as in v7. If either is eligible, detach that CPU request into one
logical CPU retry record and latch one guaranteed sequencer access. The CPU observed
a wait and retains its purpose, command, address, data, lanes and waited count.
The count saturates at `FFFFFFFF` and counts logical wait edges, including a
presentation deferred by the sequencer. Its preamble requirement remains satisfied.
When the sequencer access completes, the parked CPU request has first claim for a
physical reissue on that same edge. It is presented on the following edge with
preamble already satisfied. Re-resolve the mapping and lock before an ordinary
READY, refusal or another LOCK_WAIT. Another guaranteed access between certified
replies cannot defer that reissue. If CPU control flow discards the logical request,
including a prefetch discarded by a branch or WAITIRQ, cancel only that CPU record.
An unrelated sequencer request holds the physical latch until completion.

The retry qualifier adds a response encoding, with no additional master, request or
grant path. Clearing the lock on a video tick does not qualify the earlier bus access
on that edge. The next physical presentation sees the change. Each certified reply
was issued before any transfer side effect, and each retry that receives READY can
commit exactly once. The endpoint never observes a speculative access behind a
physically latched request.

## Issue priority

When the latch is free, choose the first applicable class in this order.

1. The forced CPU retry at the end of a borrowed-lock access.
2. An eligible reserved timed peripheral write.
3. Eligible critical PCM refill.
4. CPU own request, stack fill or spill, retaining their existing relative order.
5. Urgent stream refill and the first request of a prepared best-effort WAIT action.
   Ties follow channel priority. One prepared WAIT action gets at most one promotion.
6. CPU prefetch.
7. Normal sequencer request, on an edge with no physically presented access and no
   earlier issue. A preceding completion edge alone is insufficient.

A normal channel gets up to eight grants in a visit. Visit channels 0 through 3,
skip units that cannot issue, and resume at the next channel after eight grants.
Charge both list fetch and both halves of every COPY word, including lock-refused
attempts. A continuously eligible channel with competing traffic can wait behind
at most 24 other normal grants. Guaranteed traffic is outside this count. It does
not imply an elapsed time bound without normal opportunities. CPU instructions that
need no bus request can execute while a sequencer request is latched.

A normal grant made before the next CPU demand has at most two presented edges.
On the last of them ordinary arbitration can issue a new CPU request. A timed
or critical grant may also displace the CPU's issue on its own issue edge.
These are per-access costs. Cumulative displacement depends on eligible demand.

## Service proof

Let R be the first issue-arbitration edge on which the operation is eligible.
Absolute timed requests choose R by spec. A tail publication or post-tick FIFO
threshold on edge E takes effect in this proof at R = E+1. A request is considered
presented from the edge following its issue, so a same-edge completion and issue
do not count as two external bus operations.

| Physical request at start of R | Latest first free eligible arbitration edge |
| --- | --- |
| Nothing | R |
| CPU ROM or shorter fixed-latency access | R+2, from at most three presented response edges |
| CPU lockable access with preamble remaining | R+1, then READY or certified LOCK_WAIT |
| CPU retry already due for presentation | R, READY or certified LOCK_WAIT |
| Sequencer request already active, no CPU retry required | R+1 |
| Sequencer request already active, forced CPU retry required | R+2, from last sequencer response through R+1 and the forced retry at R+2 |

The case of an undecided retry on the last line covers both continued lock and release.
On READY the CPU request is done. On LOCK_WAIT a ready guaranteed request can issue
immediately. Every legal old request is covered, including a RAM/GFX sequencer request
with two presented edges left and the 640 raster without a preamble.

A timed peripheral write issues by R+2 and completes by R+3. There is no result-dependent
or lockable endpoint in the timed class. With one eligible timed contender, a critical
PCM read can additionally wait through its issue and presented edge. In the worst
case the timed write borrowed a certified lock and forces one more presentation after
its commit. This is free for guaranteed issue on R+4. The RAM read then presents on
R+5 and R+6. Thus the PCM word commits by R+6, or by E+7 for an eligibility
trigger on E. Sixteen-edge spacing of timed eligibility prevents a second timed
contender within that bound. A previous timed access active when R starts is already
in the table and spacing prevents another eligible timed contender before R+6.

The public bound is **12 advancing edges from R, inclusive**. The verified paths
use at most four for a timed write and seven for a PCM word. Bus or device state
which offers a different wait duration must not enter the timed class. A channel supplies eligibility only while active and uncancelled, and the machine must be advancing. Startup fetch and arming
have no elapsed edge bound. The sample spacing of 362 or 363 advancing edges
leaves enough time for the published refill bound even at sustained saturation.
See [peripherals v12](../devices/mmio-v12.md) for the FIFO watermarks and guarantee.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
