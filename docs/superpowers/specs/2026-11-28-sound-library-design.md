<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 LIBSND design proposal

**Status** Proposed. Common guest library linking and error conventions follow proposed ADR 0020.

## Scope and existing behavior

LIBSND is one guest C library for sample playback, synth, MOD music and short effects. Native
C, HolyC32 and the typed Lisp bridge call the same exported symbols. Move the current MOD
parser, period tables, effects and tracker into that library. The existing MOD player and
Copper Steps remain front ends, and the synth demo uses the public voice API. Keep the
library and demo sources separate from the compiler, kernel, microcode and Lisp runtime.
The device and timing proposals own their interfaces. The Lisp bridge is its own deliverable.

The device has two independent banks of eight voices, private 2 MiB sample RAM and a single
hardware filter. Sample RAM uses the word-aligned `SRAM_ADDR` and auto-incrementing
`SRAM_DATA` registers. A write completing on edge e is visible to the device on e. The
mixer emits exactly 44,100 stereo frames per 16,000,000 edges. A sample end event can set
one of eight sticky STATUS bits and raise IRQ 5. The channel's sample parameters are
double-buffered when already playing. A CONTROL write with play set restarts from point
zero and latches pending parameters. POSITION is read-only.
[Sound hardware](../../../spec/devices/mmio-v3.md) · [ADR 0012](../../adr/0012-sound-system.md)

The current player parses and bounds-checks MOD files, reads sample data in chunks and uses
cumulative `TimeMs`/`TaskSleep` deadlines. Its tick routine truncates `40,000,000 / BPM`
to whole edges before carrying the kernel-tick remainder. It already tests note periods, sample
swaps, flow commands and an 8-channel file larger than the initial task heap. The existing
synth demo needs fixed voice indices for sync, ring modulation and envelope reads.
[Guest sound guide](../../../examples/sound/README.md) · [Existing MOD player](../../../system/sound/mod_playback.HC) · [Existing synth demo](../../../system/sound/synthdemo.HC)

## Ownership, errors and API

`snd_init` calls `SoundAcquire` and records the calling kernel task. Repeated initialization
in that task is idempotent. Other tasks receive busy and can continue using graphics.
Initialize from the program entry task. Keep the session tied to that loaded program and
its entry task lifetime, so a reused numeric task ID cannot inherit stale resource state.
Sibling kernel tasks can send requests to the owner. Calls that touch device or playback
state stay on the owner, including calls from the same loaded program. Lisp logical processes
share one kernel task and one sound state. The owner serializes calls through the sound service.
[Kernel sound ownership](../../../spec/abi/kernel-v1.md#sound-device-ownership)

`snd_shutdown` stops the owner's playback, disables its filter output, discards library
resources and invalidates their handles. The cooperative kernel claim persists until the
task ends under the existing ABI. The same task may reinitialize. On exit, kill or a fatal
trap, kernel cleanup already clears the hardware channel and voice controls and filter
output before releasing the claim. Queued PCM and RAM bytes persist. An acquiring program
starts with an empty allocation directory and uploads the data it intends to play.

Return a signed status, with zero for success, or write the value to a checked caller-provided
output. Use the common ABI's error codes for invalid ranges and handles, state conflicts,
space exhaustion and failed device operations. Use 32-bit scalar parameters and fixed-width
records passed only by pointer. No varargs, struct-by-value calls, foreign callbacks or
addresses into sample RAM cross the public boundary. Build `build/libsnd.o` and put the
identical object at `/SYS/LIB/LIBSND.O`. Include the shared C/HolyC32 header and link it as an
explicit library object beside the normal libc input on both host and guest.
[ELF guest libraries](../../../spec/abi/elf-v1.md#program-and-library-objects) · [C calling convention](../../../spec/abi/c-calling-v1.md)

| Public operations | Contract |
| --- | --- |
| Init, shutdown, master and filter | Set explicit stereo master levels and validated cutoff, resonance and filter mode. The filter is shared by the whole owner's program. |
| Sample upload, free and playback | Accept signed 8-bit or little-endian signed 16-bit buffers with a byte count. Use a sample handle, length in points, optional loop in points, Q16.16 rate, volume, pan and filter routing. Report active playback via a separate channel handle. |
| Synth reserve, configure, gate and stop | Allocate a voice or reserve a fixed bank for sync and ring's previous-voice dependency. Use validated phase, waveform, pulse width, ADSR, volume, pan and route. Expose ENV and OSC as read-only values. |
| MOD load begin, step and cancel | Stage one song cooperatively. A step returns pending, completed or a negative status. Return the omitted instrument count at completion. |
| MOD play, pause, resume, stop, jump and position | Report order, row, tick, speed, BPM and playback state. Keep loaded song data across stop. Dispose of it on unload or shutdown. |
| Effect playback and update | Start a resident sample or a short sequence of synth note, gate, pitch and volume updates. The owner supplies event timing or uses the next pending deadline. Hardware performs envelope shaping, filtering and mixing. |

Keep raw device access in one private backend. Validate address, width, extent and all register
fields before access. In the default flagged mode, sample the owning task's `FAULT_COUNT`
around bounded groups of MMIO. If the count changes or `OUTW` reports unfinished words, return
a device-refusal error and withhold the affected resource. A saturated count before a group
cannot prove completion. Return a fault-observation error before starting a new ordinary batch.
Never clear the caller's latch, change strict mode or infer the cause of a new refusal from an
older first-fault record. With strict mode enabled, the same refused access can trap before
the library returns or rolls back a partial batch. The normal kernel trap and task cleanup
rules then apply. The sound library installs no trap guard.

A multi-write operation can have earlier successful writes. On a returned failure, quarantine
affected lanes until the library verifies that they stopped. Release a failed staged upload
only when no playing or pending channel refers to its extent. It remains unpublished, and a
later allocator user must rewrite it before play. Always set the port address explicitly at the
start of a transfer or retry. In the pre-refusal profile, legal access depends on validation and
the cooperative ownership contract.

## Allocation and playback rules

- Use a bounded table of 64 resident sample handles, including the 31 possible MOD instruments,
  and a contiguous first-fit arena with 4-byte-aligned extents and coalescing on free.
  Store the true byte length and pad the last word with zero. A 16-bit sample must contain
  an even number of bytes. Validate bank limits by subtraction before adding an offset.
  Free returns busy while an active or pending channel refers to the handle. Failed allocation
  leaves existing samples untouched. Handles contain a slot and generation, fit in a positive
  Lisp fixnum and become stale on free or shutdown. Never alias a still-observable stale handle
  when a generation is exhausted.
- Reserve an extent before upload and publish its handle only after every write has completed.
  Set SRAM_ADDR explicitly for each bounded transfer. Use `OUTW` for aligned bulk words when
  available. Pack unaligned inputs or short tails without reading past the caller's buffer.
  The development fallback uses the existing packed writes. The allocator bounds transfers within the port’s 2 MiB capacity and protects other extents from wraparound.
- Music reserves the same physical sample channels as the current player, 0–3 or 0–7.
  Starting music with a conflicting owner allocation returns busy without disturbing it.
  Stop or natural end releases the music reservation and stops only those lanes. Four-channel
  songs leave four lanes for sample effects. Eight-channel songs still leave the synth bank
  available for effects. An exhausted sample bank returns busy. Effects never steal tracker or
  explicitly reserved synth lanes.
- For effect allocation, prefer the lowest-numbered free lane. If no free lane exists, a
  strictly higher-priority effect may take the lowest-priority effect lane, resolving ties
  by oldest allocation then physical index. Equal priority returns busy. A steal stops the old
  voice before reusing it and invalidates that playback handle. A one-shot lane is reusable
  once CONTROL reports that playback has ended. A synth release remains allocated until ENV
  reaches zero, unless a permitted steal or explicit stop ends it sooner.
- Preserve playback widths and flags, volume and pan bounds, minimum eight-point loops, and
  MMIO gain and filter semantics. Convert notes with an integer checked table. For frequency
  input, compute nearest `Hz × 2^24 / 44,100` for synth and the corresponding `× 2^16`
  points-per-frame value for samples, with checked shifts, quotients and remainders. Sample
  notes use a supplied root note and its playback rate, scaled by the semitone interval. A4
  gives synth phase increment 167,392. The sample rate limit is `0x80000`. Preserve the MOD
  period and finetune tables independently of these general note conversions.

## MOD migration and cooperative loading

Move the existing parser, period tables, effects and tracker into private C files under LIBSND.
Link existing C and HolyC32 test fixtures against this core. Keep the path prompt, bundled file,
background mode, Ctrl-C behavior, 4/8-channel tags, supported effects and existing silent
handling of instruments that exceed available sample RAM. Use the library allocator and backend
for channel commands and allocation. Maintain the first-row and offset behavior MCP already
asserts. [MOD core](../../../system/libsnd/mod_tick.c) · [Sound integration](../../../tests/integration/sound_kernel.sh)

- `snd_mod_load_begin` copies a bounded path and records the initial FAT file size and stamp.
  It creates one private load transaction. The previous stopped song remains queryable.
  While a replacement is pending, `snd_mod_play` and `snd_mod_unload` return busy. An active
  tracker or an existing load also blocks a new load. Staging leaves resident sound effect
  reservations intact.
- `snd_mod_load_step` advances one bounded stage. Read and validate the header and layout
  first, then read patterns in bounded chunks and verify their extents before the first
  sample-port write. A call performs at most one file read or one private upload, up to 32 KiB,
  plus bounded metadata work. It returns a named positive pending result until complete.
  Before any upload and again before commit, compare the file's type, length and stamp
  with the initial observation. No sample channel is reserved until `snd_mod_play`.
- Stable malformed and truncated files report corruption before any sample MMIO. Recheck the
  file identity before returning a layout error so a concurrent replacement is distinguished
  from a stable bad file. A missing or changed entry after begin reports a named source-changed
  failure. Stable read failures retain their I/O error. A change noticed after staging can
  leave bytes and a port address in unused device space. It publishes no handles or song state
  and cannot overwrite live sample extents. Check the stamp as well as the byte count.
- On normal cancellation or failure, discard staged pattern bytes and release all tentative
  extents, including any uploaded portion. Old content in released extents has no allocation
  and must be overwritten before playback. A successful final step publishes new song state
  and samples together, then frees the previous stopped song. If the old allocation limits
  available space, the caller may unload it before beginning a replacement.
- `snd_mod_load_cancel` ends the transaction without touching transport controls. MODPLAY
  and Copper Steps check Ctrl-C before each step and cancel from their own UI loops. Storage
  errors and omissions are statuses. Path prompting, key handling and user messages stay in
  the front ends. Cancellation leaves the previous stopped song and its position query
  intact. `snd_shutdown` cancels staging before tearing down playback and releasing
  library resources. The maximum cancellation delay is one in-flight bounded step plus the
  owner's scheduling delay.

Load resident effects and song assets before starting the tracker. Synchronous bulk sample
upload can take longer than one tracker interval and returns busy during active playback.
Resident effects remain available. A future streaming service can use the same edge deadlines.

## Guest time and transport

The precise backend captures a two-word `TimeEdges64` epoch E at play start. The first row tick
is due at E. Keep elapsed integer edges as two words with carry, compute ordering on full
two-word deadlines, and expose those words to callers. The low word wrapping does not reset a
song or reorder pending events. Use the low-word `SleepUntil` only for future deltas through
`0x7fffffff`. For a longer wait, use a checkpoint within that interval and reread the clock.
A late deadline is immediately due.

Represent the intended elapsed time by `W + F / M + R / B` with `M = 2^32`, whole edges W,
unsigned Q0.32 fraction F, current BPM B and `0 <= R < B`. Initialize W, F and R to zero.
After processing a tracker tick, add `40,000,000 div B` to W and `40,000,000 mod B` to R.
If R reaches B, subtract B and carry one edge into W. A constant-tempo segment retains its
remainder exactly. For a new tempo, convert the old R by adding `floor(R × M / old_B)` into F,
carry into W and reset R to zero before setting the new B. Leave F and R alone when the tempo
does not change. Each transition drops less than one Q0.32 unit from the unrounded timeline.
Use two-word addition and bounded integer division in the guest implementation.

The intended integral deadline is `E + ceil(W + F / M + R / B)`, so the timer does not aim
before the represented time. For exact ceiling, compute `q = floor(R × M / B)` and
`r = (R × M) mod B`. Add q to F and include the carry in W. Add one more edge exactly when
the resulting fractional word or r is nonzero. Compute these values without modifying F or R.
A 125 BPM tick takes 320,000 edges. A six-tick row takes 1,920,000 edges. At a constant
127 BPM, the first relative deadline is 314,961 and deadline 127 is 40,000,000.

On a row's tick zero, process MOD Fxx in ascending channel order. F01–F1F changes row speed,
F20–FFF changes the tempo of the interval leaving that tick, and F00 stops immediately.
If a row contains multiple speed or tempo commands, the last command in each category wins.
F00 takes precedence over both. Nothing in the command changes the time of the tick on which
it was read. A jump starts the target order at row and tick zero on the next update, with
pending row effects cleared. Stop and jump touch only the reserved music lanes.

The fallback uses `TimeMs` at play start as its scheduler-tick epoch. Extend elapsed time
with unsigned differences between readings within the 32-bit half range, including when the
low word wraps. Differences are multiples of 10 ms even when the raw value wraps. For an
intended integral elapsed edge d, target scheduler tick `ceil(d / 160,000)` after the epoch.
For a future target, sleep the number of outstanding ticks times 10 ms, with bounded
checkpoints for long waits. A due event runs without another sleep. The quantization adds
0–159,999 nominal edges after an intended edge and does not change the ideal tracker
timeline. Measure actual scheduling and write delay separately. No backend uses host time.

One `snd_update` samples the guest time once and processes at most 32 due events. Select
the earliest intended integral edge each time. Process a tracker tick first when it ties an
effect. Process tied effects by creation order, then by sequence order within each effect.
When the budget runs out with due work left, report pending and expose that earliest edge
again. Lateness can delay register writes while event order and target deadlines remain fixed.
Use the next deadline to multiplex input, graphics and effects. Wait through `SoundWait`
only when its completion cannot hide an earlier timed event. Ordinary lane inspection leaves
unrelated STATUS bits alone.

Alarm expiry marks the target time. Dispatch can be delayed by interrupt masking, a native
block-operation chunk, an equal-priority slice or higher-priority work. Measure idle,
interactive contention and the bounded IRQ-disabled path separately in guest edges at
specified priorities. Continuous higher-priority work or an owner that does not service due
events has no general lateness bound. Report those delays separately from tempo rounding.

Pause freezes both tracker state and the remaining edge interval, while stopping only its
music lanes. Resume schedules the next tick from that interval and retriggers continuing
notes from their effective sample starts because POSITION is read-only. Effects continue
independently during pause.

## Lisp boundary

The typed bridge checks numeric ranges, converts fixnums and fixed-point values, and accepts
checked byte-vector slices through a rooted, aligned staging area or a validated synchronous
borrow. The library completes or copies an upload before returning. It retains no Lisp heap
address. Bridge-owned handles are tagged by resource kind and active sound session. Treat
them as transient foreign values. Release them before saving, because a reachable foreign
handle makes a band unsaveable. A world band keeps portable sample bytes, instrument
definitions and desired song or effect state as ordinary Lisp data. Reacquire the live
device and recreate resources explicitly. Lisp can schedule a nonblocking update through
its logical scheduler. A blocking kernel alarm cannot hold an arbitrary peer Lisp process
waiting behind a sound call.
[Lisp language and kernel bridge](../../../spec/lang/lisp-v1.md) · [Lisp world design](2026-11-27-lisp-world-design.md)

## Delivery and verification

1. Pin the kernel/ISA baseline and land the shared library convention. Build and link the C
   and HolyC32 examples against the same artifact. Check guest and host explicit linking.
2. Deliver the validated sound backend, deterministic allocator, sample and synth voices and
   small effect API. Exercise unaligned and tail uploads, 16-bit alignment, exactly full
   SRAM, stale handles, in-use free, allocation failure, priority stealing and a refusal
   seen without losing a pre-existing task latch. Check that a strict-mode refusal takes the
   documented trap/cleanup route instead of expecting a library status.
3. Move the one MOD core and its tests. Migrate MODPLAY, Copper Steps and the synth demo.
   Preserve their console and sound regressions, including claim contention, 8-channel
   sample offset and stable file rejection without a register change. Cancel a multi-chunk
   load after staging, and replace a file with a same-length new generation during staging.
   Verify that both discard tentative extents and retain the old song and resident effects.
   Add a small HolyC32 program that accepts a key to play an effect during music and prove
   a sample effect never interrupts a reserved music channel.
4. Drive the guest via MCP `sound_inspect` and bounded `sound_measure` calls. Use exact rate,
   ADSR frame, pan and sample-position fixtures and monitor WAV bytes as a second oracle.
   The existing 16,000,000-edge measurement yields exactly 44,100 frames. Check steady
   125 and 127 BPM, Fxx change boundaries, deadlines straddling low-word wrap, 10 ms fallback
   rounding, equal-edge music/effect ordering and bounded catch-up. Compare the mixed-tempo
   schedule with an independent fixed-point oracle and its unrounded timeline with a
   rational oracle. Measure scheduler lateness separately under stated contention. Benchmark
   scalar upload versus OUTW in guest edges.
   Test normal exit, kill and a deliberately trapped owning task, then reacquire from a
   second task and confirm new output stops and old RAM bytes are not treated as allocations.
5. Run `make test` with bounded fixtures, `make test-sound-software` and the existing desktop
   sound checks. Evidence for extensive soak and measured benchmarks belongs to explicit
   targets. Lisp integration uses the one shared typed bridge and bounded guest evidence.

## Owner decisions and proposed defaults

The owner confirmed a single cooperative sound owner and an in-memory effect sequence.
Use sample effects over four-channel music and synth effects over eight-channel music.
The editor phase can define a persistent effect format.

- Move the current MOD parser, tables, effects and tracker into one shared LIBSND C core.
  Keep MODPLAY and Copper Steps as front ends, preserving their existing shell and key behavior.
- Recreate the allocation directory for every new sound owner. Sample RAM bytes persist on
  release while handles and allocation state belong to the old session.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
