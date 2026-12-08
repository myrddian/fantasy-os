<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Timed sample batches for live MOD playback

This extends ADR 0032's CPU bus-unit sequencer with atomic updates to native sample
channels. LIBSND continues to interpret the loaded MOD and the sound device continues to
advance and mix its individual sample voices. Public MOD calls and file input are unchanged.

## SQ00 contract

- System feature bit 2 at `F005E018` indicates timed sample batches. Aperture version 1,
  existing bits, synth timed reservations, disk, PCM, and graphics behavior retain their
  current contracts. Sample ownership uses SOUND authority bits 23:16 for lanes 7:0. Sample
  jobs have a nonzero sample mask, no synth bits, and no DESC or DATA. Live sample jobs
  conflict on overlapping masks. Kernel admission keeps these jobs under the existing
  sound task claim. LIBSND submits only for its reserved music lanes.
- A sample job consists of timed WAITs and their adjacent SAMPLE_BATCH records, followed
  by END. WAIT modes 5 and 6 select an absolute low guest-edge word or a sound sample
  counter respectively, with the existing forward half range. The next command pair is
  `{0x90000000 | count, 0}`, where count is 0 through 128. It is followed by `ceil(count/2)`
  pairs of inline payload in LIST in order. Each payload word is `0xA0000000 | lane << 25 |
  register << 22 | value`, where registers 0 through 7 select START through CONTROL in
  ascending address order and value is unsigned 22 bits. `0xB0000000 | lane << 25` clears
  that lane's sticky sample STATUS bit with native W1C semantics. The second word of an
  odd final pair is zero. Payload is not an executable opcode. The kernel's existing
  private LIST copy makes the full stream immutable. `count=0` commits an empty tick.
- All payload reads use existing normal list grants through the CPU's transaction latch.
  The full payload must be buffered, with static lane/value checks complete, on an earlier
  edge than the target, including the header of an empty batch. A miss is terminal LATE
  and applies no part of the batch. There is
  no guarantee of prefetch progress under sustained CPU bus pressure, as for other normal
  list fetches. A prepared batch commits on the exact target edge after the ordinary bus
  presentation and before MIX. Mode 5 therefore affects the first sample at or after the
  specified edge. Mode 6 affects exactly the specified mixed sample. The local sound commit
  requires no new bus presentation and uses no timed synth reservation or additional stall.
  An already prepared commit due on the final advancing HALT edge is part of that edge.
- Validate ordered writes against shadow state for the affected sample channels, including
  the native PLAY/staged segment rules, and commit all affected sample state or none. The
  ordered side effects of stop, stage, tune, clear, and start are preserved. Batches with
  disjoint lane masks may commit together. A completed CPU write of the job's
  `SEQ_CONTROL=STOP` on the target edge wins in the bus presentation phase. Ordinary
  sample register writes still precede the prepared batch. Cooperative CPU writers synchronize
  with the same library owner. An invalid batch enters ERROR and preserves prior commits.
- On success PC skips WAIT, header and payload. PROGRESS counts atomic batches, including
  empty ones, and survives ERROR, CANCELLED, and DONE. The existing channel inspection uses
  the same PC/state/error/events and progress fields. Snapshots save partial fetch state,
  fully prepared words and timing state. SQ01 versions the expanded CPU snapshot as C ABI
  20 and machine snapshot 17, with explicit loading of v16 and previously supported snapshots.
  IRQ and retirement use the existing channel terminal events. No extra IRQ is emitted
  per tracker tick.
- The private `SeqStopStatus(handle, out)` stops the job, obtains terminal PC and progress
  under the kernel lock, and revokes it. Library pause, jump, stop, and fallback reconcile
  committed progress before touching lanes. Task teardown revokes jobs before stopping
  voices under the existing ownership and quiescence rules. Handle discovery stays optional.

## Library and delivery graph

LIBSND runs the existing tracker interpreter ahead against a recording backend. A bounded
multi-tick list uses the resulting ordered register changes and the same rational tick
clock. A working logical checkpoint is separate from planning. Any client query or
cancel derives its cursor from committed progress. Missing support, resource refusal,
overlong payload, or missed commitment retain the CPU implementation from the first
uncommitted tick. F00 must stop playback and release music lanes exactly once. A playback
fault or a delayed application must never repeat the committed prefix.

| Node | Depends on | Owner | Approval evidence |
| --- | --- | --- | --- |
| SQ00 timing and ownership | ADR 0032 | Coordinator | Independent review of this contract |
| SQ01 hardware and snapshot | SQ00 | Hardware implementer | Atomicity, misses, STOP, exact sample, snapshot and regression tests |
| SQ02 kernel lifecycle | SQ00 | Coordinator | Ownership, stable stop/status and task-death review |
| SQ03 LIBSND live playback | SQ00, SQ01, SQ02 | LIBSND implementer | Native entry point, logical cursor, CPU fallback and transport tests |
| SQ04 benchmark and docs | SQ01–SQ03 | Coordinator | Same two MODs, separate preparation and timed playback cost, audio and commit evidence |

The A/B retains the prior two six-second scores and the same emulator and absolute
capture length. Measure retiring CPU work and kernel/list setup, service calls and
committed batches. Audio correctness must use the intended sample deadlines and native
register semantics. The baseline CPU completes writes over several edges or sample
frames. Its waveform and the newly atomic path may legitimately differ. Verify sound is
live and individual sample channels are used, and compare timed playback against an
independent atomic reference wherever the playback engine changes the mix boundary.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
