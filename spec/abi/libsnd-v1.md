<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# LIBSND guest ABI, version 1

Include `cons32_snd.h` in C or HolyC32 and pass `build/libsnd.o` as an explicit host linker
input. The system disk installs the same object at `/SYS/LIB/LIBSND.O` and the header at
`/SYS/INCLUDE/cons32_snd.h`. Pass `LIBSND.O` as an explicit guest `LD` input alongside the
normal libc input. See [ELF objects](elf-v1.md#program-and-library-objects) and the
[C calling convention](c-calling-v1.md).

## Calling and ownership

Functions return a signed `Cons32DeviceStatus` and use 32-bit scalar arguments. Records contain
consecutive unsigned 32-bit words in declaration order and pass by pointer. The input records
`SndSamplePlay` and `SndVoiceSpec` occupy 36 and 32 bytes. `SndVoiceState`, an output record,
occupies eight bytes. Records and scalar output pointers are word-aligned. Sample input byte
buffers may have any alignment. Callers supply a guest RAM buffer they may read or write for
its full extent. The library consumes inputs synchronously and retains no caller address. A
returned error leaves output storage untouched.

Call `snd_init` from the program entry task. The kernel supplies `TaskArgv` to that task. The
library claims sound through `SoundAcquire`, stops playback and disables filter output before
starting with an empty allocation directory. Repeating initialization from the owner succeeds.
With an active session, another task in the loaded program receives `CONS32_DEVICE_BUSY`.
Without an active session, a spawned sibling receives `CONS32_DEVICE_INVALID` on `snd_init`.
An entry task in another program receives the kernel's acquisition result. The four conversion
functions ending in `_hz` or `_note` can be called independently of sound ownership.

`snd_shutdown` stops both banks and disables filter output. It invalidates every library handle
and cancels any staged sample or MOD upload. The owner can reopen a session with `snd_init`. The kernel
claim persists until the owning task exits, is killed or traps. Kernel cleanup stops playback,
disables filtering and releases the claim. Sample RAM bytes and already queued PCM remain in the
device. A newly loaded program creates its own empty allocation directory. See
[Kernel sound ownership](kernel-v1.md#sound-device-ownership).

The version 5.0 backend issues validated scalar MMIO. Cooperating callers keep register and
sample RAM access on the library owner. Library initialization, shutdown and ordinary inspection
leave the hardware's sticky end flags alone. `CONS32_DEVICE_INVALID` covers invalid ranges,
buffers, handles or inactive sessions. `CONS32_DEVICE_NO_SPACE` covers exhausted sample slots or
no contiguous extent of the required size. `CONS32_DEVICE_BUSY` covers ownership conflicts,
protected or exhausted playback lanes and sample allocation or writes while music is reserved.
`CONS32_DEVICE_CONFLICT` reports a running music lane whose sample width would change in place.
Use [the shared status definitions](../../compiler/runtime/include/cons32_device.h) for values.

## Master and filter

`snd_set_master` takes independent left and right gains from 0 to 255. `snd_set_filter` takes a
cutoff from 0 to 2,047, a resonance from 0 to 15, and a bit mask of `SND_FILTER_LOW`,
`SND_FILTER_BAND` and `SND_FILTER_HIGH`. Zero mode bypasses filter output. The filter is shared by
all lanes. See [sound MMIO](../devices/mmio-v3.md) for gain, routing and filter behavior.

## Samples and sample channels

Use `snd_sample_upload` to reserve, fill and publish a sample in one call. For bounded transfers,
call `snd_sample_begin` to reserve a byte count and format and receive a staged handle. Append
bytes with `snd_sample_write`, passing the offset of the next unwritten byte. Each write takes
1 through `SND_UPLOAD_LIMIT` bytes. Each non-final write has a length divisible by four. Call
`snd_sample_commit` after writing the full sample to make the same handle playable. Use
`snd_sample_free` to cancel a staged handle or release a published sample. Freeing a sample used
by a playing or pending lane returns busy.

The formats are `SND_SAMPLE_S8` for signed 8-bit points and `SND_SAMPLE_S16` for little-endian
signed 16-bit points. Samples have a positive byte count, even for `SND_SAMPLE_S16`. The library
uses 64 slots and a 2 MiB first-fit arena with four-byte-aligned starts. It zero-pads the tail of
the last word and keeps the original length for extent checks. Adjacent freed extents form one
available gap. A full synchronous upload may span many bounded writes. Allocate and upload
while music is stopped.

For `snd_sample_play`, fill `SndSamplePlay` with a published sample handle, a point offset into
it, a nonzero length in points and an optional loop within that segment. `loop_start` counts
from the segment start. Set `loop_length` to zero for one-shot playback or to at least eight
points for looping. `rate` is Q16.16 points per output frame, from zero through `SND_RATE_MAX`.
`volume` and `pan` each range from 0 to 255. Zero pan is left and 255 is right. `flags` can
contain `SND_SAMPLE_IRQ` and `SND_SAMPLE_FILTER`. Playback width follows the sample format.
Success returns a channel handle for `snd_sample_position` and `snd_sample_stop`. Position
counts points from the segment start. An ended or stopped channel's handle becomes stale.

## Synth voices and allocation policy

`snd_voice_reserve` reserves a physical index from 0 to 7 for manual configuration and gating.
This lets callers choose preceding voices for sync and ring. `snd_voice_start` chooses an
automatic lane, configures it and opens its gate. Both return a voice handle. `snd_voice_configure`
keeps the current gate. `snd_voice_gate` takes 0 for release or 1 for attack. An automatic lane
becomes free when its gate is closed and ENV reaches zero. A fixed reservation persists until
`snd_voice_stop` or shutdown. `snd_voice_stop` clears CONTROL and invalidates the handle.
`snd_voice_inspect` returns the hardware ENV and OSC bytes as unsigned words.

In `SndVoiceSpec`, `frequency` is the 24-bit phase increment and `pulse_width` is a 12-bit
value. `control` allows any combination of the sync, ring and test bits, with either a single
waveform bit or zero for silence. `attack_decay` and `sustain_release` contain the corresponding
upper and lower nibbles. `volume` and `pan` are byte values. `route` is 0 for the dry path or
1 for the filter. Use the [hardware register definitions](../devices/mmio-v3.md) for waveform,
envelope, oscillator and preceding-voice behavior.

Automatic sample and synth lanes are allocated independently. Take the lowest-numbered free
lane. If none is free, an effect can replace an automatic lane with a strictly lower priority.
Choose the lowest priority first, then the oldest allocation, then the lowest-numbered lane.
Music lanes and fixed synth reservations stay protected. All handle kinds are opaque positive
values that fit a Lisp fixnum. Free, stop, steal and shutdown retire the relevant handle. Within
a loaded program, a slot retires from use before its generation could wrap.

`snd_voice_freq_hz` rounds `Hz × 2^24 / 44,100` to the nearest phase increment. Valid input is
0 to 44,099 Hz. `snd_sample_rate_hz` rounds `Hz × 2^16 / 44,100` to the nearest rate. Valid input
is 0 to 352,800 Hz. Ties round up. `snd_voice_freq_note` takes a MIDI note from 0 to 127 and
looks up the nearest equal-tempered phase increment with MIDI 69 at 440 Hz. MIDI 69 yields
167,392. `snd_sample_rate_note` takes two MIDI notes and a valid root rate, using a Q1.24 table
for the within-octave ratio and an exact power of two for the octave. It rounds the resulting
word to nearest with ties up and rejects a result above `SND_RATE_MAX`.

## Reserved tracker channels

`snd_music_reserve` claims indices 0–3 or 0–7 as a group. A conflicting effect prevents the
whole reservation. Repeating the current count succeeds. `snd_music_release` stops and frees
the reserved group. `snd_music_start` starts or restarts one reserved channel and latches its
segment, tune settings and flags. `snd_music_stop` silences one channel and releases its
sample pins while retaining its reservation. `snd_music_tune` sets rate, volume and pan.

`snd_music_stage` stages a segment via the hardware's pending START, LENGTH and loop registers.
Its `SndSamplePlay` record is checked with the same range rules as a start. Stage preserves rate,
volume and pan. The scalar backend temporarily sets rate to zero so a sample end cannot latch a
partially staged segment. Use `snd_music_tune` to set rate, volume and pan. Use
`snd_music_start` to set flags or change the width of a playing lane. On a playing lane the
library pins the possibly active sample and any staged sample until it stops, restarts or its
natural end is observed. Use the MOD transport for tracker-owned lanes.

## Cooperative MOD loading

`snd_mod_load_begin` accepts a NUL-terminated path of 1 to 255 bytes. It copies the path and
records the file's size and FAT change stamp. Keep the calling task's current directory
stable during a load that uses a relative path.

Call `snd_mod_load_step` until it returns success or a negative status. Each call does up to
one bounded file read or one private sample upload of at most 32 KiB. On
`CONS32_DEVICE_PENDING`, call it again when convenient. Only success writes the number of
omitted instruments to the output word. A stable malformed file returns `SND_MOD_CORRUPT`
before any sample writes. A deleted file or a different type, size or stamp returns
`SND_MOD_SOURCE_CHANGED`. Stable file read errors retain their kernel status.

The previous stopped song stays available to `snd_mod_position` until commit. A pending
load makes a second begin, play or unload return busy. Beginning a load while playback is
playing or paused also returns busy. `snd_mod_load_cancel` is idempotent for the owner.
Cancellation and load failure discard staged allocations while leaving the old song and
resident effects available. A failed transfer can leave data in released sample RAM.
Later allocations must finish writing their own data before they become playable.

Commit publishes a stopped song. The 31 possible instruments share the same 64 slots and
2 MiB arena as resident effects. Instruments that cannot obtain a slot or contiguous extent
are counted as omitted and play silently. Both the previous and replacement song need
space until the replacement commits. Unloading the previous song first makes its space
available. The supported tags and tracker commands are in the
[guest sound guide](../../examples/sound/README.md).

## MOD transport

`SndModPosition` is a 32-byte output record. It reports the order, row and tick of the next
tracker event, current speed, BPM, state, number of channels and number of orders. The first
three fields use zero-based indices. The state values are `SND_MOD_STOPPED`, `SND_MOD_PLAYING`
and `SND_MOD_PAUSED`. A position query with no loaded song returns invalid and leaves its
output unchanged.

`snd_mod_play` acquires the required sample lanes and starts schedule at order, row and tick
zero with an initial speed of six and tempo of 125 BPM. The first tick is due at the play
epoch. An occupied music lane prevents play without affecting the competing audio.
`snd_mod_pause` stops only the music lanes and freezes the remaining edge interval. The
reservation persists. `snd_mod_resume` retriggers continuing notes from their effective
starts. Hardware position is read-only. A paused or playing song can jump to a valid order
via `snd_mod_jump`. This clears active notes and pending row effects, keeps speed, BPM and
deadline, and reads the target row at the next tracker event. `snd_mod_stop` releases the
music lanes and keeps the song. F00 stops in the same way. `snd_mod_unload` discards a
stopped song. Effects keep their lanes and continue through pause, jump and stop.

## Deadlines and effects

`SndEdge` is an eight-byte word pair in low, high order. The version 5.0 backend reports
nominal guest edges since `snd_init`, quantized to 160,000 edges per 10 ms scheduler tick.
Call `snd_time` or service the library at least once per 32-bit half range of kernel
milliseconds so elapsed time stays unambiguous. A MOD deadline uses cumulative exact
remainders at constant tempo and Q0.32 precision across tempo changes. The deadline exposed
by `snd_next_deadline` is the ceiling in guest edges. The fallback waits until the first
scheduler tick at or after that edge. Dispatch and register writes may occur later.

`snd_update` samples the clock once and handles at most 32 due events in deadline order.
Tied events run tracker first, then effects by creation order, then by step order within
one effect. Pending means another event is already due. Negative status reports the
first failed event in the batch. Use `snd_next_deadline` to query the earliest remaining
event. A pending result from that query leaves its output untouched and means the
schedule is empty. `snd_wait` blocks for a future deadline or a bounded checkpoint
and returns pending for a checkpoint. A due deadline returns immediately.

On a machine with [timed sample batches](../devices/mmio-v12-sample.md), LIBSND can
prepare bounded lists of native sample-channel updates while playing a MOD. The
source file, sample arena, effect interpretation and transport remain the ordinary
MOD implementation. `snd_next_deadline` reports the next CPU service event, which
can be the end of a window of device-serviced tracker ticks. `snd_mod_position`
reports the next logical tracker tick from committed list progress. Pause, jump,
stop and shutdown stop the pending generation before changing or releasing the music
lanes. On unavailable hardware, refused admission or a list error, LIBSND services
the remaining uncommitted ticks with its scalar backend. A timed tick applies its
ordered sample changes together at the guest-edge deadline before the mixer runs.
`snd_wait` can return success early for a delegated MOD service deadline if the list
terminates. Call `snd_update` and query the next deadline as usual.

The v5.1 build, `build/libsnd-v5.1.o`, samples the kernel's absolute two-word edge epoch.
`snd_wait` uses `SleepUntil` once the deadline is within the upcoming half range and uses a
bounded `SleepEdges` checkpoint for more distant targets. A logical Lisp caller uses the
bridge's `:snd-await` operation to wait for the next scheduled event while peers can run.

A dedicated v5.1 guest task can call `snd_sample_wait(channel)` on a live playback handle
created with `SND_SAMPLE_IRQ`. It uses the kernel's `SoundWait` for an end or loop boundary,
consumes only that channel's bit and reaps completed playback. It can consume an end event
which arrived just before the wait. The library clears that channel's stale bit at the start
of each playback. Invalid or already retired handles return `CONS32_DEVICE_INVALID`.

The profiled sample uploader writes full words in masked batches of at most 32 words using
`OUTW`, stages unaligned words in RAM and writes the padded tail with a checked scalar
store. On `CONS32_DEVICE_REFUSED`, the staged extent can contain an accepted prefix, but its
logical written count stays at the last successful call. Retry the same chunk or cancel it.


`snd_effect_sample` queues one resident sample segment to start after a 32-bit delay in
edges. A queued segment keeps its sample resident. It claims a playback lane when due.
`snd_effect_sample_at` accepts an explicit absolute `SndEdge` deadline. For immediate
allocation and an immediate busy result, use `snd_sample_play`.

`snd_effect_synth` copies 2 to 16 `SndEffectStep` records, each 16 bytes, from the caller.
Each step gives a nondecreasing offset in guest edges, a 24-bit frequency, byte volume and
a gate bit. The first gate must be one and the last gate zero. The `SndVoiceSpec` supplies the
remaining oscillator and envelope settings. Steps supply frequency and volume throughout.
`snd_effect_synth_at` takes an explicit absolute schedule origin instead of the clock at
the call. A sequence holds its voice through rests while allowing a higher-priority effect
to steal the lane. Its final step releases the gate and automatic voice.
The two effect kinds share eight queue slots. They compete for physical lanes under the
same priority rules as direct playback. Allocation or playback conflicts report busy at
the corresponding queue or dispatch operation. `snd_effect_cancel` cancels a pending
effect or stops its active lane. A cancellation, steal or natural end retires its handle.

On a sequencer-enabled machine the profiled LIBSND can delegate the next synth transition
after starting its voice. The transition must change exactly one voice register and have a
future deadline in the sequencer's forward half range. The library submits a private timed
list for that register and retains the scheduled event for normal service and lifetime
tracking. If admission fails or the write is still outstanding at service, the library
cancels the list before applying the normal writes. Voice steal, cancellation and shutdown
cancel any delegated transition before reusing or stopping its voice. The timed write can
take effect at the intended deadline while the application task is asleep. Callers continue
to service later events through the existing functions. The hardware window is documented
in [peripherals v12](../devices/mmio-v12.md#wait-and-timing).

Resident sample playback keeps its existing hardware backend. The private `SND_SEQ_RESIDENT_TRIAL`
setting in `system/libsnd/seq_policy.h` enables comparison with eligible scheduled, dry, finite
unity-rate clips. The library prepares the private ring before dispatch and publishes the
tail when the original effect is due. If the stream has not bound by then or a free sample
lane is unavailable, normal dispatch handles the effect. The trial is disabled in the
packaged build pending measurement against the resident sample channel. Both builds expose
the same application ABI.

## Prepared synth clips

A `SndSynthClip` has an initial `SndVoiceSpec`, a pointer to caller-owned event
storage, its capacity in events, and the populated count. A `SndSynthEvent`
has three u32 words in order, `offset`, `kind`, and `value`. Offsets are guest
edges relative to the absolute `SndEdge` supplied to `snd_synth_clip_at`. Each
clip starts gated on, accepts between 1 and `SND_SYNTH_CLIP_MAX_EVENTS` (255)
events, and ends with a gate-off event. Offsets are positive, strictly
increasing, and at most `0x7FFFFFFF`.

| Event kind | Value and effect |
| --- | --- |
| `SND_SYNTH_FREQUENCY` | 24-bit phase increment |
| `SND_SYNTH_PULSE_WIDTH` | Pulse width from 0 through `0xFFF` |
| `SND_SYNTH_WAVE` | Zero or one of the four waveform bits. Keeps gate, sync, ring, and test. |
| `SND_SYNTH_VOLUME` | Volume from 0 through 255 |
| `SND_SYNTH_GATE` | Zero releases the note. One enters attack. |

`snd_synth_clip_at(clip, priority, origin, out)` copies the clip on admission
and returns an opaque clip handle through `out`. A session can have one clip
pending or playing. The normal sound service loop starts it with `snd_update`
at the origin and uses `snd_next_deadline` and `snd_wait` for any later service.
The sequencer backend prepares eligible events as a private list for the owned
voice. It checks at least 160,000 edges of first-event lead immediately before
admission and at least 2,048 edges between events. The list's ordinary waits
leave the timed reservation free until shortly before each planned change.
The library retains a CPU path for devices or event timing that cannot admit
the list. If an admitted job fails, service resumes after its committed prefix.
`snd_synth_clip_cancel(handle)` cancels a pending clip or stops its active
voice, including any delegated changes. A higher-priority voice steal or
session shutdown cancels its job before reusing the voice.
On the profiled backend, waiting for the earliest library deadline can return
`CONS32_DEVICE_PENDING` on a clip completion or error IRQ before the requested
edge. Call `snd_update` and query the next deadline after that checkpoint.

The six catalog builders populate caller storage. Each takes a voice patch
and a destination `SndSynthClip` with `events` and `capacity` initialized.
Times are guest edges and the generated gate-off is included in the count.
Pitch, pulse width and volume use the units of `SndVoiceSpec`.

| Builder | Effect |
| --- | --- |
| `snd_clip_arpeggio` | Cycle through a caller's MIDI notes for the requested repeats. |
| `snd_clip_vibrato` | Alternate pitch around the initial frequency. |
| `snd_clip_portamento` | Move pitch from the initial frequency to a target. |
| `snd_clip_pulse_sweep` | Move pulse width from the initial width to a target. |
| `snd_clip_tremolo` | Repeatedly reduce volume and return to the initial peak. |
| `snd_clip_tone_noise` | Change a tonal waveform to noise and then release the gate. |

Applications can also write typed events directly for their own score or effect.
[SID-style examples and comparison](../../docs/research/libsnd-sid-effects.md)

## Timed sample clips

A `SndSampleClip` contains a `SndSamplePlay` segment, a pointer to an array of
`SndSampleEvent`, the array capacity and the populated count. It occupies 48 bytes.
Each event is 12 bytes in `offset`, `kind`, `value` order. A clip accepts 1 to
`SND_SAMPLE_CLIP_MAX_EVENTS` (255) events. The offset is a positive number of guest
edges from the `SndEdge` origin, at most `0x7FFFFFFF`. Offsets are nondecreasing.
Up to 128 events may share an offset and run in array order. The last event must be
a STOP at its own offset. STOP can only appear as the last event.

| Event kind | Value and effect |
| --- | --- |
| `SND_SAMPLE_CLIP_RATE` | Absolute Q16.16 points per output frame, 0 through `SND_RATE_MAX` |
| `SND_SAMPLE_CLIP_VOLUME` | Absolute volume, 0 through 255 |
| `SND_SAMPLE_CLIP_PAN` | Absolute pan, 0 left through 255 right |
| `SND_SAMPLE_CLIP_RETRIGGER` | Zero. Restarts the initial segment at point zero with its current rate, volume and pan. |
| `SND_SAMPLE_CLIP_STOP` | Zero. Stops playback and releases the lane when service next reconciles the clip. |

Use `snd_sample_clip_at(clip, priority, origin, out)` to queue the clip. Admission
copies the segment, origin and events and returns an opaque clip handle. A session
can have one sample clip and one synth clip pending or playing. The sample stays
resident until the clip retires. At the origin, `snd_update` claims a native sample
lane and starts the initial segment. The ordinary sample priority rules apply and
the tracker keeps its reserved lanes. A one-shot that finishes naturally keeps its
lane available for later scheduled retriggers. `snd_sample_clip_cancel(handle)`
cancels a pending clip or stops its lane. Cancellation, completion, a higher-priority
sample stealing the lane, or session shutdown retires the handle and releases its
reference to the resident sample. An unavailable lane reports busy at initial service.

Use `snd_next_deadline` and `snd_wait` for the next CPU service event. At a shared
CPU deadline, a sample clip runs after tracker work, queued effects and the synth
clip. LIBSND can delegate timestamp groups as [timed sample batches](../devices/mmio-v12-sample.md)
with enough preparation lead and spacing. An armed group applies all its writes on
the target edge before the mixer runs. Scalar service uses the same write order and
may span a mixed frame. Admission refusal or unavailable timed batches uses scalar
service. If an admitted job ends early, LIBSND stops it and resumes scalar service
after its last committed group. If committed progress cannot be recovered, LIBSND
stops the clip and reports `CONS32_DEVICE_REFUSED`. On v5.1, `snd_wait` can return
pending when the delegated sample job ends early, including while waiting for
another sound event. It reports each terminal notification once and uses one
millisecond edge checks when an interrupt wait would leave another job or deadline
unobserved. Call `snd_update` and query the next deadline again. Cooperative
dispatchers can instead use `snd_sample_clip_ended`. It returns one while the
session owner's sample list has reached a terminal state awaiting reconciliation,
and zero otherwise. This query leaves playback state untouched.
[Sample clip example](../../examples/sound/README.md#automate-a-sample-voice)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
